#include "Services/XJEditorSceneService.h"
#include "Geometry/XJRayIntersection.h"
#include <optional>

#include "ECS/XJEntity.h"
#include "ECS/XJNode.h"
#include "ECS/XJScene.h"
#include "ECS/Component/XJCameraComponent.h"
#include "ECS/Component/XJSceneAssetComponents.h"
#include "ECS/Component/XJTransformComponent.h"
#include "ECS/Component/Material/XJSurfaceMaterialComponent.h"
#include "ECS/Component/XJSceneAssetComponents.h"
#include "ECS/Component/XJLightComponent.h"
#include "ECS/Component/XJScriptComponent.h"
#include "ECS/Component/XJColliderComponent.h"
#include "ECS/Component/XJRigidBodyComponent.h"
#include "ECS/Component/XJCharacterControllerComponent.h"
#include "ECS/Component/XJPhysicsJointComponent.h"

#include "Asset/Loader/XJMeshAssetLoader.h"
#include "Asset/XJAssetRegistry.h"
#include "Asset/Instantiation/XJSceneInstantiator.h"
//材质
#include "Render/Resource/XJMaterialFactory.h"
#include "Asset/Importer/XJMaterialImporter.h"
//材质参数
#include "Asset/Serialization/XJMaterialAssetSerializer.h"
#include "Asset/Serialization/XJShaderAssetSerializer.h"
#include "Render/Shader/XJShaderParameter.h"
#include "Render/Material/XJSurfaceMaterialBindingUtils.h"
#include "Render/XJLightSceneUtils.h"
#include "Tools/XJCameraGizmoGeometry.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <unordered_map>
#include <unordered_set>

namespace XJ
{
    namespace
    {
        constexpr uint32_t kMaxMaterialSlotCount = 64;
        constexpr size_t kMaterialInspectorCacheMaxEntries = 256;

        bool IntersectRayGizmoSegment(const glm::vec3& origin, const glm::vec3& direction,
            float maxDistance, const glm::vec3& start, const glm::vec3& end,
            float radius, float& distance)
        {
            const glm::vec3 edge = end - start;
            const float edgeLengthSquared = glm::dot(edge, edge);
            if (edgeLengthSquared <= 1.0e-12f)
                return false;

            const glm::vec3 offset = origin - start;
            const float projection = glm::dot(direction, edge);
            const float denominator = edgeLengthSquared - projection * projection;
            float segmentT = denominator > 1.0e-8f
                ? glm::clamp((projection * glm::dot(direction, offset) - glm::dot(edge, offset)) / denominator,
                    0.0f, 1.0f)
                : glm::clamp(glm::dot(edge, offset) / edgeLengthSquared, 0.0f, 1.0f);
            float rayT = glm::clamp(glm::dot(start + segmentT * edge - origin, direction), 0.0f, maxDistance);
            segmentT = glm::clamp(glm::dot(origin + rayT * direction - start, edge) / edgeLengthSquared,
                0.0f, 1.0f);
            rayT = glm::clamp(glm::dot(start + segmentT * edge - origin, direction), 0.0f, maxDistance);
            const glm::vec3 separation = origin + rayT * direction - start - segmentT * edge;
            if (glm::dot(separation, separation) > radius * radius)
                return false;
            distance = rayT;
            return true;
        }

        const char* DescribeTransformFailure(XJTransformStatus status)//描述变换失败
        {
            switch (status)
            {
                case XJTransformStatus::Success:
                    return "";

                case XJTransformStatus::InvalidArgument:
                    return
                        "Invalid Transform value. "
                        "World scale must be non-negative.";

                case XJTransformStatus::InvalidHierarchy:
                    return "Transform hierarchy is invalid.";

                case XJTransformStatus::NonInvertibleParent:
                    return
                        "The parent transform cannot represent "
                        "the requested value.";

                case XJTransformStatus::NonFiniteResult:
                    return
                        "Transform result exceeds the supported "
                        "numeric range.";
            }

            return "Unknown Transform failure.";
        }

        bool IntersectRayTriangle(
            const glm::vec3& origin,
            const glm::vec3& direction,
            const glm::vec3& v0,
            const glm::vec3& v1,
            const glm::vec3& v2,
            float maxDistance,
            XJRayAABBHit& outHit)
        {
            constexpr float epsilon = 0.000001f;
            const glm::vec3 edge1 = v1 - v0;
            const glm::vec3 edge2 = v2 - v0;
            const glm::vec3 p = glm::cross(direction, edge2);
            const float determinant = glm::dot(edge1, p);
            if (std::abs(determinant) <= epsilon)
                return false;

            const float inverseDeterminant = 1.0f / determinant;
            const glm::vec3 t = origin - v0;
            const float u = glm::dot(t, p) * inverseDeterminant;
            if (u < 0.0f || u > 1.0f)
                return false;

            const glm::vec3 q = glm::cross(t, edge1);
            const float v = glm::dot(direction, q) * inverseDeterminant;
            if (v < 0.0f || u + v > 1.0f)
                return false;

            const float distance = glm::dot(edge2, q) * inverseDeterminant;
            if (distance < 0.0f || distance >= maxDistance)
                return false;

            const glm::vec3 normal = glm::cross(edge1, edge2);
            outHit.Hit = true;
            outHit.Distance = distance;
            outHit.Position = origin + direction * distance;
            outHit.Normal = glm::dot(normal, normal) > epsilon
                ? glm::normalize(normal)
                : glm::vec3(0.0f);
            return true;
        }

        bool RaycastSubmeshTriangles(
            const XJMesh& mesh,
            const XJSubmesh& submesh,
            const glm::mat4& model,
            const glm::vec3& rayOrigin,
            const glm::vec3& rayDirection,
            float maxDistance,
            XJRayAABBHit& outHit)
        {
            const auto& positions = mesh.GetCpuPositions();
            const auto& indices = mesh.GetCpuIndices();
            if (positions.empty() || indices.empty() || submesh.IndexCount < 3)
                return false;

            const uint32_t endIndex = submesh.FirstIndex + submesh.IndexCount;
            if (endIndex > indices.size())
                return false;

            bool found = false;
            float closestDistance = maxDistance;
            for (uint32_t index = submesh.FirstIndex; index + 2 < endIndex; index += 3)
            {
                const uint32_t i0 = indices[index];
                const uint32_t i1 = indices[index + 1];
                const uint32_t i2 = indices[index + 2];
                if (i0 >= positions.size() || i1 >= positions.size() || i2 >= positions.size())
                    continue;

                const glm::vec3 v0 = glm::vec3(model * glm::vec4(positions[i0], 1.0f));
                const glm::vec3 v1 = glm::vec3(model * glm::vec4(positions[i1], 1.0f));
                const glm::vec3 v2 = glm::vec3(model * glm::vec4(positions[i2], 1.0f));
                XJRayAABBHit triangleHit;
                if (IntersectRayTriangle(
                        rayOrigin,
                        rayDirection,
                        v0,
                        v1,
                        v2,
                        closestDistance,
                        triangleHit))
                {
                    closestDistance = triangleHit.Distance;
                    outHit = triangleHit;
                    found = true;
                }
            }
            return found;
        }

        XJAssetRef RendererSource(XJEntity& entity)
        {
            if (entity.HasComponent<XJModelInstanceComponent>())
                return entity.GetComponent<XJModelInstanceComponent>().Model;
            if (entity.HasComponent<XJMeshAssetRefComponent>())
                return entity.GetComponent<XJMeshAssetRefComponent>().Mesh;
            return {};
        }

        XJSurfaceMaterial* InspectorMaterial(XJScene& scene, XJEntity& entity, uint32_t slot)
        {
            if (entity.HasComponent<XJModelInstanceComponent>())
            {
                // All generated parts share the instance's selected material.
                auto parts = scene.XJGetEcsRegistry().view<XJGeneratedModelNodeComponent, XJSurfaceMaterialComponent>();
                for (auto id : parts)
                    if (parts.get<XJGeneratedModelNodeComponent>(id).InstanceRoot == entity.XJGetUUID())
                        return parts.get<XJSurfaceMaterialComponent>(id).XJGetMaterial(slot);
                return nullptr;
            }
            return entity.HasComponent<XJSurfaceMaterialComponent>()
                ? entity.GetComponent<XJSurfaceMaterialComponent>().XJGetMaterial(slot) : nullptr;
        }

        bool IsValidMeshAsset(XJAssetRegistry& assetRegistry, XJAssetHandle meshAsset)//是否有模型资产
        {
            if (meshAsset == 0)
                return false;

            auto meta = assetRegistry.GetMeta(meshAsset);
            return meta.has_value() && meta->Type == XJAssetType::Mesh;
        }

        bool IsValidMaterialAsset(XJAssetRegistry& assetRegistry, XJAssetHandle materialAsset)//是否有材质资产
        {
            if(materialAsset == 0)
                return false;
            
            auto meta = assetRegistry.GetMeta(materialAsset);
            return meta.has_value() && meta->Type == XJAssetType::Material;
        }

        void EnsureTransformComponent(XJEntity& entity)
        {
            if (entity.HasComponent<XJTransformComponent>())
                return;

            auto& transform = entity.AddComponent<XJTransformComponent>();
            transform.SetLocalTRSEuler({0, 0, 0}, {0, 0, 0}, {1, 1, 1});
        }

        std::shared_ptr<XJSurfaceMaterial> CreateMaterialForSlot(XJEntity& entity, uint32_t slotIndex, XJAssetRegistry& assetRegistry, const std::shared_ptr<XJTexture>& defaultTexture, const std::shared_ptr<XJSampler>& defaultSampler)//创建材质插槽
        {
            if (entity.HasComponent<XJMaterialAssetRefComponent>())
            {
                const auto& materialRef = entity.GetComponent<XJMaterialAssetRefComponent>();

                if (slotIndex < materialRef.Materials.size())
                {
                    const auto& materialAssetRef = materialRef.Materials[slotIndex];

                    if (materialAssetRef.IsValid())
                    {
                        auto meta = assetRegistry.GetMeta(materialAssetRef.Handle);
                        if (meta && meta->Type == XJAssetType::Material)
                        {
                            auto materialAsset = XJMaterialImporter::ImportMaterial(meta->SourcePath.string());
                            if (materialAsset)
                            {
                                materialAsset->mHandle = meta->Handle;
                                materialAsset->mName = meta->Name;
                                materialAsset->mPath = meta->SourcePath;
                            
                                return XJMaterialFactory::GetInstance()->GetOrCreateFromAsset(*materialAsset, defaultTexture, defaultSampler);
                            }
                        }
                    }
                }
            }

            return XJMaterialFactory::GetInstance()->GetOrCreateDefaultMaterial(defaultTexture, defaultSampler);
        }

        bool RebuildSurfaceMeshRenderData(XJEntity& entity, XJAssetHandle meshAsset, XJAssetRegistry& assetRegistry, XJSceneInstantiateContext& instantiateContext, const std::shared_ptr<XJTexture>& defaultTexture, const std::shared_ptr<XJSampler>& defaultSampler)//设置默认材质
        {
            if (!defaultTexture || !defaultSampler)
                return false;

            XJMeshAssetLoadContext loadContext;
            loadContext.Registry = &assetRegistry;
            loadContext.MeshCache = &instantiateContext.MeshCache;

            std::shared_ptr<XJMesh> gpuMesh = XJMeshAssetLoader::LoadMesh(meshAsset, loadContext);
            if (!gpuMesh)
                return false;
                
            const uint32_t submeshCount = gpuMesh->GetSubmeshCount();
            if(submeshCount == 0)
                return false;

            const uint32_t materialSlotCount = gpuMesh->GetMaterialSlotCount();
            if (materialSlotCount == 0)
                return false;

            XJMaterialAssetRefComponent* materialRefs =nullptr;

            if (entity.HasComponent<
                    XJMaterialAssetRefComponent>())
            {
                materialRefs = &entity.GetComponent<
                    XJMaterialAssetRefComponent>();
            }
            else
            {
                materialRefs = &entity.AddComponent<
                    XJMaterialAssetRefComponent>();
            }

            // 保留场景中已有材质，缺少的槽使用空引用表示默认材质。
            // 如果新 Mesh 槽更少，resize 也会删除无效尾部引用。
            materialRefs->Materials.resize(
                materialSlotCount);
            
            if(entity.HasComponent<XJSurfaceMaterialComponent>())
            {
                entity.RemoveComponent<XJSurfaceMaterialComponent>();
            }

            auto& renderComponent = entity.AddComponent<XJSurfaceMaterialComponent>();

            for (uint32_t submeshIndex = 0; submeshIndex < submeshCount; ++submeshIndex)
            {
                const XJSubmesh* submesh = gpuMesh->GetSubmesh(submeshIndex);
            
                if (!submesh)
                    continue;
            
                auto material = CreateMaterialForSlot(
                    entity,
                    submesh->MaterialSlot,
                    assetRegistry,
                    defaultTexture,
                    defaultSampler);
                
                if (!material)
                {
                    entity.RemoveComponent<XJSurfaceMaterialComponent>();
                
                    return false;
                }
            
                renderComponent.AddMesh(
                    gpuMesh,
                    material,
                    submeshIndex);
            }

            return renderComponent.XJGetMeshCount() > 0;
        }

        std::optional<XJEditorEntityView> BuildEntityViewRecursive(XJEntity* entity, const XJEditorSceneService::ShouldExposeEntityCallback& shouldExposeEntity)
        {
            if (!entity || entity->HasComponent<XJGeneratedModelNodeComponent>())
                return std::nullopt;

            XJEditorEntityId entityId = static_cast<XJEditorEntityId>(entity->XJGetUUID());

            if (shouldExposeEntity && !shouldExposeEntity(entityId))
                return std::nullopt;

            XJEditorEntityView view;
            view.ActiveSelf = entity->IsActiveSelf();
            view.Id = static_cast<XJEditorEntityId>(entity->XJGetUUID());
            view.Name = entity->XJGetName().empty() ? "XJUnnamed" : entity->XJGetName();
            //获取所有组件
            view.HasTransform = entity->HasComponent<XJTransformComponent>();
            const auto source = RendererSource(*entity);
            view.HasMesh = source.IsValid();
            view.MeshAsset = source.Handle;
            view.HasLight = entity->HasComponent<XJLightComponent>();
            view.HasCamera = entity->HasComponent<XJCameraComponent>();
            view.HasSceneRef = entity->HasComponent<XJSceneAssetRefComponent>();
            view.HasScript = entity->HasComponent<XJScriptComponent>();
            //查看信息

            if (view.HasSceneRef)
            {
                const auto& sceneRef = entity->GetComponent<XJSceneAssetRefComponent>();
                view.SourceSceneUri = sceneRef.SourceScene.ToUri();
            }

            for (XJNode* child : entity->XJGetChildren())
            {
                if (XJEntity* childEntity = dynamic_cast<XJEntity*>(child))
                {
                    auto childView = BuildEntityViewRecursive(childEntity, shouldExposeEntity);
                    if (childView.has_value())
                        view.Children.push_back(std::move(childView.value()));
                }
            }

            return view;
        }

        XJEditorMaterialParameterType ToEditorMaterialParameterType(XJShaderParameterType type)//编辑参数类型
        {
            switch (type)
            {
                case XJShaderParameterType::Float: return XJEditorMaterialParameterType::Float;
                case XJShaderParameterType::Int: return XJEditorMaterialParameterType::Int;
                case XJShaderParameterType::Bool: return XJEditorMaterialParameterType::Bool;
                case XJShaderParameterType::Vec2: return XJEditorMaterialParameterType::Vec2;
                case XJShaderParameterType::Vec3: return XJEditorMaterialParameterType::Vec3;
                case XJShaderParameterType::Vec4: return XJEditorMaterialParameterType::Vec4;
                case XJShaderParameterType::Color3: return XJEditorMaterialParameterType::Color3;
                case XJShaderParameterType::Color4: return XJEditorMaterialParameterType::Color4;
                case XJShaderParameterType::Texture2D: return XJEditorMaterialParameterType::Texture2D;
                case XJShaderParameterType::TextureCube: return XJEditorMaterialParameterType::TextureCube;
                default: return XJEditorMaterialParameterType::None;
            }
        }

        XJEditorMaterialParameterValue ToEditorMaterialParameterValue(const XJMaterialParameterValue& value)//编辑参数值
        {
            return std::visit(
                [](const auto& v) -> XJEditorMaterialParameterValue
                {
                    return v;
                },
                value);
        }

        XJMaterialParameterValue ToRuntimeMaterialParameterValue(const XJEditorMaterialParameterValue& value)//运行时材质参数值
        {
            return std::visit(
                [](const auto& v) -> XJMaterialParameterValue
                {
                    return v;
                },
                value);
        }

        struct MaterialInspectorCacheEntry
        {
            std::filesystem::path MaterialPath;
            std::filesystem::file_time_type MaterialWriteTime{};
            std::filesystem::path ShaderPath;
            std::filesystem::file_time_type ShaderWriteTime{};
            std::vector<XJEditorMaterialParameterView> Parameters;
        };

        // Inspector 只在编辑器主线程读取此缓存。缓存最终 UI 快照，避免每帧
        // 重新解析材质和 Shader JSON，也不会向运行时材质暴露可变资产对象。
        std::unordered_map<XJAssetHandle, MaterialInspectorCacheEntry> gMaterialInspectorCache;

        std::optional<std::filesystem::file_time_type> GetFileWriteTime(const std::filesystem::path& path)
        {
            if (path.empty())
                return std::nullopt;

            std::error_code ec;
            const auto writeTime = std::filesystem::last_write_time(path, ec);
            if (ec)
                return std::nullopt;

            return writeTime;
        }

        bool IsMaterialInspectorCacheValid(
            const MaterialInspectorCacheEntry& entry,
            const std::filesystem::path& materialPath)
        {
            if (entry.MaterialPath != materialPath)
                return false;

            const auto materialWriteTime = GetFileWriteTime(materialPath);
            if (!materialWriteTime || *materialWriteTime != entry.MaterialWriteTime)
                return false;

            const auto shaderWriteTime = GetFileWriteTime(entry.ShaderPath);
            return shaderWriteTime && *shaderWriteTime == entry.ShaderWriteTime;
        }

        void InvalidateMaterialInspectorCacheEntry(XJAssetHandle materialHandle)
        {
            if (materialHandle != 0)
                gMaterialInspectorCache.erase(materialHandle);
        }

        void PopulateMaterialSlotParameters(XJEditorMaterialSlotView& slot, XJAssetRegistry& assetRegistry)
        {
            if (!slot.HasMaterialAsset || slot.MaterialAsset == 0)
                return;
        
            auto meta = assetRegistry.GetMeta(slot.MaterialAsset);
            if (!meta || meta->Type != XJAssetType::Material)
                return;
        
            const std::filesystem::path materialPath = meta->SourcePath.lexically_normal();
            slot.MaterialPath = materialPath;

            auto cacheIt = gMaterialInspectorCache.find(slot.MaterialAsset);
            if (cacheIt != gMaterialInspectorCache.end() &&
                IsMaterialInspectorCacheValid(cacheIt->second, materialPath))
            {
                slot.ShaderPath = cacheIt->second.ShaderPath;
                slot.Parameters = cacheIt->second.Parameters;
                return;
            }

            auto materialAsset = XJMaterialAssetSerializer::LoadFromFile(materialPath);
            if (!materialAsset)
            {
                gMaterialInspectorCache.erase(slot.MaterialAsset);
                return;
            }
        
            slot.ShaderPath = materialAsset->ShaderPath;
        
            if (materialAsset->ShaderPath.empty())
            {
                gMaterialInspectorCache.erase(slot.MaterialAsset);
                return;
            }
        
            auto shaderAsset = XJShaderAssetSerializer::LoadFromFile(materialAsset->ShaderPath);
            if (!shaderAsset)
            {
                gMaterialInspectorCache.erase(slot.MaterialAsset);
                return;

            }

            slot.Parameters.clear();
            slot.Parameters.reserve(shaderAsset->Schema.Parameters.size());
        
            for (const auto& def : shaderAsset->Schema.Parameters)
            {
                XJEditorMaterialParameterView parameter;
                parameter.Name = def.Name;
                parameter.DisplayName = def.DisplayName.empty() ? def.Name : def.DisplayName;
                parameter.Type = ToEditorMaterialParameterType(def.Type);
                parameter.Editable = def.Editable;
                parameter.HasRange = def.HasRange;
                parameter.Min = def.Min;
                parameter.Max = def.Max;
                parameter.Category = def.Category;
                parameter.IsOverride = materialAsset->HasParameterOverride(def.Name);

                if (const XJMaterialParameterValue* value = materialAsset->FindParameter(def.Name))
                    parameter.Value = ToEditorMaterialParameterValue(*value);
                else
                    parameter.Value = ToEditorMaterialParameterValue(def.DefaultValue);
            
                slot.Parameters.push_back(std::move(parameter));
            }

            const auto materialWriteTime = GetFileWriteTime(materialPath);
            const auto shaderWriteTime = GetFileWriteTime(slot.ShaderPath);

            // 时间戳读取失败时不缓存，避免把临时失败或坏文件永久保留在 Inspector。
            if (!materialWriteTime || !shaderWriteTime)
                return;

            MaterialInspectorCacheEntry entry;
            entry.MaterialPath = materialPath;
            entry.MaterialWriteTime = *materialWriteTime;
            entry.ShaderPath = slot.ShaderPath;
            entry.ShaderWriteTime = *shaderWriteTime;
            entry.Parameters = slot.Parameters;
            gMaterialInspectorCache[slot.MaterialAsset] = std::move(entry);

            if (gMaterialInspectorCache.size() > kMaterialInspectorCacheMaxEntries)
                gMaterialInspectorCache.clear();
        }

        bool ApplyRuntimeMaterialTextureParameter(
            XJSurfaceMaterial& runtimeMaterial,
            const std::string& parameterName,
            XJAssetHandle textureHandle,
            const std::shared_ptr<XJTexture>& defaultTexture,
            const std::shared_ptr<XJSampler>& defaultSampler)
        {
            if (!defaultTexture || !defaultSampler)
                return false;

            for (const auto& binding : runtimeMaterial.GetTextureBindings())
            {
                if (binding.ParameterName != parameterName)
                    continue;

                std::shared_ptr<XJTexture> texture = defaultTexture;
                bool enableTexture = false;

                if (textureHandle != 0)
                {
                    texture = XJMaterialFactory::GetInstance()->GetOrLoadTexture(textureHandle, defaultTexture);
                    enableTexture = texture != nullptr && texture != defaultTexture;
                }

                // Shader schema uses sampler-name bindings, while the current Unlit path
                // still also reads the legacy slot id. Update both so old and reflected
                // descriptor paths stay in sync.
                if (!binding.SamplerName.empty())
                {
                    runtimeMaterial.SetSamplerTextureView(binding.SamplerName, texture, defaultSampler);
                    runtimeMaterial.UpdateSamplerTextureViewEnable(binding.SamplerName, enableTexture);
                }

                const uint32_t slot = ResolveSurfaceTextureSlot(binding);
                runtimeMaterial.SetTextureView(slot, texture, defaultSampler);
                runtimeMaterial.UpdateTextureViewEnable(slot, enableTexture);

                return true;
            }

            return false;
        }
        
    
    }


    bool XJEditorSceneService::ReadMovePosition(XJScene& scene, XJEditorEntityId entityId, glm::vec3& localPosition, glm::dvec3& worldPosition)
    {
        auto* entity = FindEntityById(scene, entityId);
        if(!entity || !entity->HasComponent<XJTransformComponent>())
            return false;

        const auto& transform = entity->GetComponent<XJTransformComponent>();

        glm::dvec3 position;

        if (transform.ReadWorldPosition(position) != XJTransformStatus::Success)
            return false;
        

        localPosition = transform.GetLocalPosition();
        worldPosition = position;

        return true;
    }

    bool XJEditorSceneService::RestoreMovePosition(XJScene& scene, XJEditorEntityId entityId, const glm::vec3& localPosition)
    {
        auto* entity = FindEntityById(scene, entityId);

        if (!entity || !entity->HasComponent<XJTransformComponent>())
            return false;
        
        return entity->GetComponent<XJTransformComponent>().SetLocalPosition(glm::dvec3(localPosition)) == XJTransformStatus::Success;
    }

    void XJEditorSceneService::InvalidateMaterialInspectorCache(XJAssetHandle materialHandle)
    {
        InvalidateMaterialInspectorCacheEntry(materialHandle);
    }

    XJEntity* XJEditorSceneService::FindEntityById(XJScene& scene, XJEditorEntityId id)
    {
        if (id == XJ_INVALID_EDITOR_ENTITY_ID)
            return nullptr;

        auto* entity = scene.FindEntityByUUID(XJUUID{id});
        return entity && !entity->HasComponent<XJGeneratedModelNodeComponent>()
            ? entity : nullptr;
    }

    XJEditorTransformGizmoViewModel XJEditorSceneService::BuildTransformGizmoView(XJScene& scene, XJEditorEntityId entityId, XJEditorTransformSpace space)
    {
        XJEditorTransformGizmoViewModel result;

        if (entityId == XJ_INVALID_EDITOR_ENTITY_ID ||
            (space != XJEditorTransformSpace::Local &&
             space != XJEditorTransformSpace::World))
        {
            return result;
        }

        XJEntity* entity = FindEntityById(scene, entityId);

        if (!entity || !entity->IsActiveInHierarchy() || !entity->HasComponent<XJTransformComponent>())
        {
            return result;
        }

        const auto& transform = entity->GetComponent<XJTransformComponent>();

        glm::dvec3 worldPosition;

        if (transform.ReadWorldPosition(worldPosition) != XJTransformStatus::Success)
        {
            return result;
        }

        glm::dquat orientation(1.0, 0.0, 0.0, 0.0);

        if (space == XJEditorTransformSpace::Local)
        {
            if (transform.ReadWorldRotation(orientation) !=
                XJTransformStatus::Success)
            {
                return result;
            }
        }

        const double length = glm::length(orientation);

        if (!std::isfinite(length) ||
            length < 1.0e-12)
        {
            return result;
        }

        result.Visible = true;
        result.EntityId = entityId;
        result.Space = space;
        result.WorldPosition = worldPosition;
        result.Orientation = orientation / length;

        return result;
    }

    std::vector<XJEditorEntityId> XJEditorSceneService::FindEntitiesUsingAsset(XJScene& scene, XJAssetHandle assetHandle)
    {
        std::vector<XJEditorEntityId> result;

        if (assetHandle == 0)
            return result;

        const auto& registry = scene.XJGetEcsRegistry();

        const auto models = registry.view<const XJModelInstanceComponent>();
        models.each([&](entt::entity id, const XJModelInstanceComponent& instance)
        {
            if (instance.Model.Handle == assetHandle || instance.Material.Handle == assetHandle)
                if (auto* entity = scene.GetEntity(id))
                    result.push_back(static_cast<XJEditorEntityId>(entity->XJGetUUID()));
        });

        auto meshView = registry.view<XJMeshAssetRefComponent>();
        for (auto entity : meshView)
        {
            const auto& meshRef = meshView.get<XJMeshAssetRefComponent>(entity);

            if (meshRef.Mesh.Handle != assetHandle)
                continue;

            XJEntity* xjEntity = scene.GetEntity(entity);
            if (!xjEntity)
                continue;

            result.push_back(static_cast<XJEditorEntityId>(xjEntity->XJGetUUID()));
        }

        auto materialView = registry.view<XJMaterialAssetRefComponent>();
        for (auto entity : materialView)
        {
            const auto& materialRef = materialView.get<XJMaterialAssetRefComponent>(entity);

            for (const auto& material : materialRef.Materials)
            {
                if (material.Handle != assetHandle)
                    continue;

                XJEntity* xjEntity = scene.GetEntity(entity);
                if (xjEntity)
                    result.push_back(static_cast<XJEditorEntityId>(xjEntity->XJGetUUID()));

                break;
            }
        }

        auto sceneView = registry.view<XJSceneAssetRefComponent>();
        for (auto entity : sceneView)
        {
            const auto& sceneRef = sceneView.get<XJSceneAssetRefComponent>(entity);

            if (sceneRef.SourceScene.Handle != assetHandle)
                continue;

            XJEntity* xjEntity = scene.GetEntity(entity);
            if (!xjEntity)
                continue;

            result.push_back(static_cast<XJEditorEntityId>(xjEntity->XJGetUUID()));
        }

        auto scriptView = registry.view<XJScriptComponent>();
        for (auto entity : scriptView)
        {
            const auto& scripts = scriptView.get<XJScriptComponent>(entity);
            bool usesAsset = false;
            for (const auto& slot : scripts.GetSlots())
            {
                if (slot.Script.Handle == assetHandle)
                {
                    usesAsset = true;
                    break;
                }
            }
            if (!usesAsset)
                continue;
            XJEntity* xjEntity = scene.GetEntity(entity);
            if (xjEntity)
                result.push_back(static_cast<XJEditorEntityId>(xjEntity->XJGetUUID()));
        }

        return result;
    }

    XJAssetHandle XJEditorSceneService::GetMeshAssetFromEntity(XJScene& scene, XJEditorEntityId entityId)
    {
        XJEntity* entity = FindEntityById(scene, entityId);
        return entity ? RendererSource(*entity).Handle : 0;
    }

    bool XJEditorSceneService::RaycastClosestSceneEntity(
        XJScene& scene,
        const glm::vec3& rayOrigin,
        const glm::vec3& rayDirection,
        float maxDistance,
        XJEditorSceneRaycastHit& outHit)
    {
        outHit = {};

        if (maxDistance <= 0.0f || glm::length(rayDirection) <= 0.000001f)
            return false;

        float closestDistance = maxDistance;

        const auto& registry = scene.XJGetEcsRegistry();
        auto view = registry.view<XJTransformComponent, XJSurfaceMaterialComponent>();

        view.each([&](auto enttEntity, const XJTransformComponent& transform, const XJSurfaceMaterialComponent& renderComponent)
        {
            if (!transform.XJGetOwner()->IsActiveInHierarchy()) return;
            glm::mat4 worldMatrix;
            if (transform.ReadWorldMatrix(worldMatrix) != XJTransformStatus::Success) return;
            for (const auto& slot : renderComponent.XJGetSlots())
            {
                if (!slot.Mesh)
                    continue;

                const XJSubmesh* submesh = slot.Mesh->GetSubmesh(slot.SubmeshIndex);
                if (!submesh || !submesh->Bounds.IsValid())
                    continue;

                const XJBoundingBox worldBounds = submesh->Bounds.Transformed(worldMatrix);
                XJRayAABBHit boundsHit;

                if (XJIntersectRayAABB(
                        rayOrigin,
                        rayDirection,
                        worldBounds,
                        closestDistance,
                        boundsHit) &&
                    boundsHit.Hit)
                {
                    XJRayAABBHit hit;
                    if (!RaycastSubmeshTriangles(
                            *slot.Mesh,
                            *submesh,
                            worldMatrix,
                            rayOrigin,
                            glm::normalize(rayDirection),
                            closestDistance,
                            hit))
                    {
                        continue;
                    }

                    XJEntity* entity = scene.GetEntity(enttEntity);
                    if (!entity)
                        continue;

                    closestDistance = hit.Distance;
                    XJUUID selection = entity->XJGetUUID();
                    if (entity->HasComponent<XJGeneratedModelNodeComponent>())
                        selection = entity->GetComponent<XJGeneratedModelNodeComponent>().InstanceRoot;
                                    
                    outHit.Entity = static_cast<XJEditorEntityId>(selection);
                    outHit.Distance = hit.Distance;
                    outHit.Position = hit.Position;
                    outHit.Normal = hit.Normal;
                }
            }
        });

        // Light gizmo 没有普通 MeshRenderer，按其可见线框范围构造拾取包围盒。
        auto lightView = registry.view<XJTransformComponent, XJLightComponent>();
        lightView.each([&](auto enttEntity, const XJTransformComponent& transform, const XJLightComponent& light)
        {
            if (!transform.XJGetOwner()->IsActiveInHierarchy()) return;
            glm::vec3 position;
            if (transform.ReadWorldPosition(position) != XJTransformStatus::Success) return;
            XJBoundingBox bounds;
            constexpr float pointRadius = 0.3f;
            constexpr float directionalLength = 0.8f;
            constexpr float directionalHeadRadius = 0.2f;
            constexpr float spotLength = 0.8f;

            if (light.XJGetLightType() == XJLightType::Point)
            {
                bounds.Min = position - glm::vec3(pointRadius);
                bounds.Max = position + glm::vec3(pointRadius);
            }
            else
            {
                const glm::vec3 direction = XJLightSceneUtils::BuildDirection(transform);
                const float radius = light.XJGetLightType() == XJLightType::Spot
                    ? std::min(
                        std::tan(glm::radians(light.XJGetOuterAngleDegrees())) * spotLength,
                        1.0f)
                    : directionalHeadRadius;
                const float length = light.XJGetLightType() == XJLightType::Spot
                    ? spotLength
                    : directionalLength;
                const glm::vec3 end = position + direction * length;
                bounds.Expand(position - glm::vec3(0.08f));
                bounds.Expand(position + glm::vec3(0.08f));
                bounds.Expand(end - glm::vec3(radius));
                bounds.Expand(end + glm::vec3(radius));
            }

            XJRayAABBHit hit;
            if (!XJIntersectRayAABB(rayOrigin, rayDirection, bounds, closestDistance, hit) ||
                !hit.Hit || hit.Distance >= closestDistance)
            {
                return;
            }

            XJEntity* entity = scene.GetEntity(enttEntity);
            if (!entity)
                return;

            closestDistance = hit.Distance;
            outHit.Entity = static_cast<XJEditorEntityId>(entity->XJGetUUID());
            outHit.Distance = hit.Distance;
            outHit.Position = hit.Position;
            outHit.Normal = hit.Normal;
        });

        registry.view<XJCameraComponent>().each([&](const XJCameraComponent& camera)
        {
            if (!camera.XJGetOwner()->IsActiveInHierarchy()) return;
            glm::mat4 model;
            if (!CameraGizmoGeometry::TryBuildModel(camera, model))
                return;

            constexpr float pickRadius = 0.05f;
            const glm::vec3 direction = glm::normalize(rayDirection);
            float nearestSegment = closestDistance;
            bool found = false;
            for (size_t i = 0; i < CameraGizmoGeometry::Indices.size(); i += 2)
            {
                const glm::vec3 start = glm::vec3(model * glm::vec4(
                    CameraGizmoGeometry::Vertices[CameraGizmoGeometry::Indices[i]], 1.0f));
                const glm::vec3 end = glm::vec3(model * glm::vec4(
                    CameraGizmoGeometry::Vertices[CameraGizmoGeometry::Indices[i + 1]], 1.0f));
                float distance = 0.0f;
                if (IntersectRayGizmoSegment(rayOrigin, direction, nearestSegment, start, end,
                        pickRadius, distance) && distance < nearestSegment)
                {
                    nearestSegment = distance;
                    found = true;
                }
            }
            if (!found)
                return;

            closestDistance = nearestSegment;
            outHit.Entity = static_cast<XJEditorEntityId>(camera.XJGetOwner()->XJGetUUID());
            outHit.Distance = nearestSegment;
            outHit.Position = rayOrigin + direction * nearestSegment;
            outHit.Normal = glm::vec3(0.0f);
        });

        return outHit.IsValid();
    }

    XJEditorEntityId XJEditorSceneService::FindClosestMeshEntityFromRay(
        XJScene& scene,
        const glm::vec3& rayOrigin,
        const glm::vec3& rayDirection,
        float maxDistance)
    {
        XJEditorSceneRaycastHit hit;
        return RaycastClosestSceneEntity(scene, rayOrigin, rayDirection, maxDistance, hit)
            ? hit.Entity
            : XJ_INVALID_EDITOR_ENTITY_ID;
    }

    void XJEditorSceneService::DeleteEntities(XJScene& scene, const std::vector<XJEditorEntityId>& entityIds)
    {
        std::unordered_set<XJEditorEntityId> uniqueIds(entityIds.begin(), entityIds.end());

        std::unordered_set<XJEditorEntityId> removed;
        const auto collect = [&](auto&& self, XJEntity* e) -> void 
        {
            if (!e || !removed.insert(e->XJGetUUID()).second) 
                return;

            for (auto* child : e->XJGetChildren()) 
                self(self, dynamic_cast<XJEntity*>(child));
        };
        for (auto id : uniqueIds) 
            collect(collect, FindEntityById(scene, id));
        for (const auto& [id, e] : scene.GetEntities()) 
        {
            if (!e || !e->HasComponent<XJPhysicsJointComponent>()) continue;
            auto& target = e->GetComponent<XJPhysicsJointComponent>().Settings.OtherEntity;
            if (removed.contains(target)) target = XJUUID{0};
        }
        for (auto id : uniqueIds)
            if (auto* entity = FindEntityById(scene, id))
                scene.DestroyEntity(entity);
    }

    XJEditorSceneViewModel XJEditorSceneService::BuildSceneViewModel(XJScene& scene, const ShouldExposeEntityCallback& shouldExposeEntity)
    {
        XJEditorSceneViewModel viewModel;

        XJNode* root = scene.XJGetRootNode();
        if (!root)
            return viewModel;

        for (XJNode* child : root->XJGetChildren())
        {
            if (XJEntity* entity = dynamic_cast<XJEntity*>(child))
            {
                auto entityView = BuildEntityViewRecursive(entity, shouldExposeEntity);
                if (entityView.has_value())
                    viewModel.RootEntities.push_back(std::move(entityView.value()));
            }
        }

        return viewModel;
    }

    bool XJEditorSceneService::CanEditRuntimeTransform(XJScene& scene, XJEditorEntityId id)
    {
        auto* entity = FindEntityById(scene, id);
        return entity && entity->IsValid() && entity->HasComponent<XJTransformComponent>() &&
            !entity->HasComponent<XJRigidBodyComponent>() && !entity->HasComponent<XJCharacterControllerComponent>() && !entity->HasComponent<XJColliderComponent>();
    }

    void XJEditorSceneService::ApplyRuntimeInspectorEdit(XJScene& runtimeScene, const XJRuntimeInspectorEdit& edit)
    {
        auto* entity = FindEntityById(runtimeScene, edit.EntityId);
        if (!entity || !entity->IsValid()) return;

        if ((edit.LocalPosition || edit.LocalRotationDegrees || edit.LocalScale) && CanEditRuntimeTransform(runtimeScene, edit.EntityId))
        {
            auto& transform = entity->GetComponent<XJTransformComponent>();
            if (edit.LocalPosition) transform.SetLocalPosition(*edit.LocalPosition);
            if (edit.LocalRotationDegrees) transform.SetLocalEulerAngles(*edit.LocalRotationDegrees);
            if (edit.LocalScale) transform.SetLocalScale(*edit.LocalScale);
        }
        if (edit.LightIntensity && std::isfinite(*edit.LightIntensity) && *edit.LightIntensity >= 0 && entity->HasComponent<XJLightComponent>())
            entity->GetComponent<XJLightComponent>().XJSetIntensity(*edit.LightIntensity);
    }

    XJEditorTransformView XJEditorSceneService::BuildTransformView(XJScene& scene, XJEditorEntityId entityId)
    {
        XJEditorTransformView view;
        
        const auto* entity = FindEntityById(scene, entityId);
        if (!entity ||
            !entity->IsValid() ||
            !entity->HasComponent<XJTransformComponent>())
        {
            return view;
        }

        const auto& transform = entity->GetComponent<XJTransformComponent>();

        view.Valid = true;
        view.Position = transform.GetLocalPosition();
        view.Rotation = transform.GetLocalEulerAngles();
        view.Scale = transform.GetLocalScale();

        XJTransformWorldState world;
        const auto status = transform.EvaluateWorld(world);

        if (status != XJTransformStatus::Success)
        {
            view.World.Error = DescribeTransformFailure(status);
            return view;
        }
        //计算世界缩放
        const glm::dvec3 worldScale{
            std::hypot(
                world.Matrix[0].x,
                world.Matrix[0].y,
                world.Matrix[0].z),
            std::hypot(
                world.Matrix[1].x,
                world.Matrix[1].y,
                world.Matrix[1].z),
            std::hypot(
                world.Matrix[2].x,
                world.Matrix[2].y,
                world.Matrix[2].z)
        };
        //
        if (!std::isfinite(worldScale.x) ||
            !std::isfinite(worldScale.y) ||
            !std::isfinite(worldScale.z))
        {
            view.World.Error = DescribeTransformFailure(XJTransformStatus::NonFiniteResult);
            return view;
        }

        view.World.Position = glm::dvec3{world.Matrix[3]};
        view.World.Rotation = XJTransformComponent::EulerXYZFromRotation(world.Rotation);
        view.World.Scale = worldScale;
        view.World.Valid = true;

        return view;
    }

    XJEditorEntityDetailsView XJEditorSceneService::BuildEntityDetailsView(XJScene& scene, XJEditorEntityId entityId, XJAssetRegistry* assetRegistry, const ShouldExposeEntityCallback& shouldExposeEntity)
    {
        XJEditorEntityDetailsView details;

        if (shouldExposeEntity && !shouldExposeEntity(entityId))
            return details;


        XJEntity* entity = FindEntityById(scene, entityId);
        if (!entity || !entity->IsValid())
            return details;

        details.Valid = true;
        details.Id = entityId;
        details.Name = entity->XJGetName().empty() ? "XJUnnamed" : entity->XJGetName();
        details.Transform = BuildTransformView(scene, entityId);
        if (entity->HasComponent<XJPhysicsJointComponent>()) 
        {
            const auto& c = entity->GetComponent<XJPhysicsJointComponent>();
            details.Joint = XJEditorUpdateJointRequest{entityId, c.XJGetUUID(), c.Settings};
        }

        if (entity->HasComponent<XJCameraComponent>())
        {
            const auto& camera = entity->GetComponent<XJCameraComponent>();
            details.Camera.Valid = true;
            details.Camera.Fov = camera.XJGetFov();
            details.Camera.NearPlane = camera.XJGetNear();
            details.Camera.FarPlane = camera.XJGetFar();

            const char* modeNames[] = { "Orbit", "Free" };
            int modeIndex = static_cast<int>(camera.XJGetCameraMode());
            if (modeIndex >= 0 && modeIndex < 2)
                details.Camera.ModeName = modeNames[modeIndex];
            else
                details.Camera.ModeName = "Unknown";
        }

        const auto source = RendererSource(*entity);
        if (source.IsValid())
        {
            details.Mesh.Valid = true;
            details.Mesh.MeshAsset = source.Handle;
            details.Mesh.MeshUri = source.ToUri();

            XJEditorMaterialSlotView defaultSlot;
            defaultSlot.SlotIndex = 0;
            defaultSlot.HasMaterialAsset = false;
            defaultSlot.MaterialAsset = 0;
            defaultSlot.MaterialUri.clear();
            defaultSlot.DisplayName = "Default Unlit Material";
            details.Mesh.MaterialSlots.push_back(defaultSlot);

            if (source.Type == XJAssetType::Model)
            {
                auto& slot = details.Mesh.MaterialSlots.front();
                const auto material = entity->GetComponent<XJModelInstanceComponent>().Material;
                slot.HasMaterialAsset = material.IsValid();
                slot.MaterialAsset = material.Handle;
                slot.MaterialUri = material.ToUri();
                if (slot.HasMaterialAsset && assetRegistry)
                    PopulateMaterialSlotParameters(slot, *assetRegistry);
            }
            else if(entity->HasComponent<XJMaterialAssetRefComponent>())//获取mesh组件上的材质组件
            {
                const auto& materialRef = entity->GetComponent<XJMaterialAssetRefComponent>();

                for(size_t i = 0; i < materialRef.Materials.size(); ++i)//循环材质组件所有的容器  分别设置参数
                {
                    const auto& material = materialRef.Materials[i];

                    if (i >= details.Mesh.MaterialSlots.size())
                    {
                        XJEditorMaterialSlotView slot;
                        slot.SlotIndex = static_cast<uint32_t>(i);
                        slot.DisplayName = "Default Unlit Material";
                        details.Mesh.MaterialSlots.push_back(slot);
                    }
                
                    auto& slot = details.Mesh.MaterialSlots[i];
                    slot.HasMaterialAsset = material.IsValid();
                    slot.MaterialAsset = material.IsValid() ? material.Handle : 0;
                    slot.MaterialUri = material.IsValid() ? material.ToUri() : std::string{};
                    slot.DisplayName = material.IsValid() ? material.ToUri() : "Default Unlit Material";

                    if (assetRegistry && slot.HasMaterialAsset)
                        PopulateMaterialSlotParameters(slot, *assetRegistry);
                }
            }

        }

        if (entity->HasComponent<XJSceneAssetRefComponent>())
        {
            const auto& sceneRef = entity->GetComponent<XJSceneAssetRefComponent>();
            details.SceneRef.Valid = true;
            details.SceneRef.SourceSceneUri = sceneRef.SourceScene.ToUri();
            details.SceneRef.SourceEntity = static_cast<uint64_t>(sceneRef.SourceEntity);
        }

        if (entity->HasComponent<XJLightComponent>())
        {
            const auto& light = entity->GetComponent<XJLightComponent>();
            details.Light.Valid = true;
            details.Light.Type = static_cast<int>(light.XJGetLightType());
            details.Light.Enabled = light.XJGetEnable();
            details.Light.Color = light.XJGetColor();
            details.Light.Intensity = light.XJGetIntensity();
            details.Light.Range = light.XJGetRange();
            details.Light.InnerAngleDegrees = light.XJGetInnerAngleDegrees();
            details.Light.OuterAngleDegrees = light.XJGetOuterAngleDegrees();
        }

        if (entity->HasComponent<XJCharacterControllerComponent>())
        {
            details.HasCharacterController = true;
            details.CharacterController = entity->GetComponent<XJCharacterControllerComponent>();
        }
        if (entity->HasComponent<XJRigidBodyComponent>())
        {
            const auto& rigidBody = entity->GetComponent<XJRigidBodyComponent>();

            details.RigidBody.Valid = true;
            details.RigidBody.MotionType = static_cast<int>(rigidBody.MotionType);
            details.RigidBody.Mass = rigidBody.Mass;
            details.RigidBody.LinearDamping = rigidBody.LinearDamping;
            details.RigidBody.AngularDamping = rigidBody.AngularDamping;
            details.RigidBody.GravityFactor = rigidBody.GravityFactor;
            details.RigidBody.AllowSleep = rigidBody.AllowSleep;
            details.RigidBody.ContinuousCollision = rigidBody.ContinuousCollision;
            details.RigidBody.Friction = rigidBody.Friction;
            details.RigidBody.Restitution = rigidBody.Restitution;
            details.RigidBody.LockLinearX = rigidBody.LockLinearX;
            details.RigidBody.LockLinearY = rigidBody.LockLinearY;
            details.RigidBody.LockLinearZ = rigidBody.LockLinearZ;
            details.RigidBody.LockAngularX = rigidBody.LockAngularX;
            details.RigidBody.LockAngularY = rigidBody.LockAngularY;
            details.RigidBody.LockAngularZ = rigidBody.LockAngularZ;
            details.RigidBody.Enabled = rigidBody.Enabled;
        }

        if (entity->HasComponent<XJColliderComponent>())
        {
            const auto& collider = entity->GetComponent<XJColliderComponent>();

            details.Collider.Valid = true;
            details.Collider.LayerId = collider.LayerId;
            details.Collider.MixedSensorFlags = !collider.HasConsistentSensorFlag();
            details.Collider.Shapes.reserve(collider.Shapes.size());

            for (const auto& shape : collider.Shapes)
            {
                XJEditorColliderShapeView view;
                view.ShapeId = shape.ShapeId;
                view.Type = static_cast<int>(shape.Type);
                view.LocalPosition = shape.LocalPosition;
                view.LocalEuler = shape.LocalEulerDegrees;
                view.Size = shape.Size;
                view.Radius = shape.Radius;
                view.HalfHeight = shape.HalfHeight;
                view.IsSensor = shape.IsSensor;
                view.UsesRenderMesh = shape.bUseRenderMesh;

                details.Collider.Shapes.push_back(view);
            }
        }


        if (entity->HasComponent<XJScriptComponent>())
        {
            const auto& component = entity->GetComponent<XJScriptComponent>();
            details.Script.Valid = true;
            for (const auto& slot : component.GetSlots())
            {
                XJEditorScriptSlotView view;
                view.SlotId = static_cast<uint64_t>(slot.SlotId);
                view.Enabled = slot.Enabled;
                view.ScriptAsset = slot.Script.Handle;
                view.ScriptUri = slot.Script.ToUri();
                view.DisplayName = view.ScriptUri;
                view.OverrideCount = static_cast<uint32_t>(slot.FieldOverrides.size());
                if (assetRegistry && slot.Script.IsValid())
                {
                    const auto meta = assetRegistry->GetMeta(slot.Script.Handle);
                    if (meta && meta->Type == XJAssetType::Script)
                        view.DisplayName = meta->Name;
                }
                details.Script.Slots.push_back(std::move(view));
            }
        }

        return details;
    }

    void XJEditorSceneService::RenameEntity(XJScene& scene, XJEditorEntityId entityId, const std::string& name)
    {
        XJEntity* entity = FindEntityById(scene, entityId);
        if (!entity || !entity->IsValid())
            return;

        entity->XJSetName(name);
    }

    XJEditorTransformEditResult XJEditorSceneService::UpdateTransform(XJScene& scene, const XJEditorUpdateTransformRequest& request)
    {
        using Outcome = XJEditorTransformEditOutcome;
        //是否变化
        if (!IsValidTransformSpace(request.Space) ||
            !IsValidTransformFields(request.Fields))
        {
            return {
                Outcome::Rejected,
                "Invalid Transform edit space or fields."
            };
        }

        XJEntity* entity = FindEntityById(scene, request.EntityId);
        if (!entity || !entity->IsValid() || !entity->HasComponent<XJTransformComponent>())
        {
            return {
                Outcome::Rejected,
                "The target entity has no valid Transform."
            };
        }

        auto& transform = entity->GetComponent<XJTransformComponent>();

        // 仅复制到临时候选对象。
        // Owner 保持不变，使候选对象能读取同一条父链。
        // 不将整个组件赋回 ECS，避免覆盖组件身份。
        auto candidate = transform;
        const bool editPosition = HasTransformField(request.Fields, XJEditorTransformFields::Position);
        const bool editRotation = HasTransformField(request.Fields, XJEditorTransformFields::Rotation);
        const bool editScale = HasTransformField(request.Fields, XJEditorTransformFields::Scale);

        XJTransformStatus status = XJTransformStatus::Success;

        if (request.Space == XJEditorTransformSpace::Local)//如果是本地空间直接设置transform的本地位置、旋转、缩放
        {
            if (editPosition)
            {
                status = candidate.SetLocalPosition(request.Position);
            }

            if (status == XJTransformStatus::Success && editRotation)
            {
                status = candidate.SetLocalEulerAngles(request.Rotation);
            }

            if (status == XJTransformStatus::Success && editScale)
            {
                status = candidate.SetLocalScale(request.Scale);
            }
        }
        else
        {
            if (editPosition && editRotation)
            {
                const auto& angles = request.Rotation;

                if (!std::isfinite(angles.x) ||
                    !std::isfinite(angles.y) ||
                    !std::isfinite(angles.z))
                {
                    status = XJTransformStatus::InvalidArgument;
                }
                else
                {
                    status = candidate.TrySetWorldPose(
                        request.Position,
                        XJTransformComponent::
                            RotationFromEulerXYZ(angles));
                }
            }
            else if (editPosition)
            {
                status = candidate.TrySetWorldPosition(request.Position);
            }
            else if (editRotation)
            {
                status = candidate.TrySetWorldEulerAngles(request.Rotation);
            }

            // 先确定旋转，再计算对应旋转下的 lossy scale。
            if (status == XJTransformStatus::Success && editScale)
            {
                status = candidate.TrySetWorldScale(request.Scale);
            }
        }

        if (status != XJTransformStatus::Success)
        {
            return {Outcome::Rejected, DescribeTransformFailure(status)};
        }

        if (candidate.GetLocalPosition() == transform.GetLocalPosition() &&
            candidate.GetLocalRotation() == transform.GetLocalRotation() &&
            candidate.GetLocalScale() == transform.GetLocalScale())
        {
            return {Outcome::Unchanged, {}};
        }

        // 最后一步才修改真实组件。
        // SetLocalTRS 本身具有失败原子性。
        status = transform.SetLocalTRS(
            glm::dvec3{candidate.GetLocalPosition()},
            glm::dquat{candidate.GetLocalRotation()},
            glm::dvec3{candidate.GetLocalScale()});

        if (status != XJTransformStatus::Success)
        {
            return {Outcome::Rejected, DescribeTransformFailure(status)};
        }

        return {Outcome::Applied, {}};
    }

    void XJEditorSceneService::UpdateLight(XJScene& scene, const XJEditorUpdateLightRequest& request)
    {
        XJEntity* entity = FindEntityById(scene, request.EntityId);
        if (!entity || !entity->IsValid() || !entity->HasComponent<XJLightComponent>())
            return;

        auto& light = entity->GetComponent<XJLightComponent>();
        light.XJSetLightType(static_cast<XJLightType>(request.Type));
        light.XJSetEnable(request.Enabled);
        light.XJSetColor(request.Color);
        light.XJSetIntensity(request.Intensity);
        light.XJSetRange(request.Range);
        light.XJSetOuterAngleDegrees(request.OuterAngleDegrees);
        light.XJSetInnerAngleDegrees(request.InnerAngleDegrees);
    }

    void XJEditorSceneService::UpdateCamera(XJScene& scene, const XJEditorUpdateCameraRequest& request)
    {
        XJEntity* entity = FindEntityById(scene, request.EntityId);
        if (!entity || !entity->IsValid() || !entity->HasComponent<XJCameraComponent>())
            return;

        auto& camera = entity->GetComponent<XJCameraComponent>();
        camera.XJSetFov(request.Fov);
        camera.XJSetNear(request.NearPlane);
        camera.XJSetFar(request.FarPlane);
    }

    void XJEditorSceneService::UpdateCharacter(XJScene& scene, const XJEditorUpdateCharacterRequest& request)
    {
        auto* entity = FindEntityById(scene, request.EntityId);
        if (entity && entity->IsValid() && entity->HasComponent<XJCharacterControllerComponent>() && request.Settings.IsValid())
            static_cast<XJCharacterSettings&>(entity->GetComponent<XJCharacterControllerComponent>()) = request.Settings;
    }

    void XJEditorSceneService::UpdateRigidBody(XJScene& scene, const XJEditorUpdateRigidBodyRequest& request)
    {
        XJEntity* entity = FindEntityById(scene, request.EntityId);
        if (!entity || !entity->IsValid())
            return;

        if (!entity->HasComponent<XJRigidBodyComponent>())
            return;

        auto& rigidBody = entity->GetComponent<XJRigidBodyComponent>();

        // 越界值直接夹紧，不静默写入非法枚举，
        // 因为 XJPhysicsSystem 拿到越界 MotionType 会走 default 分支当 Static。
        rigidBody.MotionType = static_cast<XJMotionType>(
            std::clamp(request.MotionType, 0, 2));

        // 质量必须为正；非法输入保持原值，避免把"用户正在输入的 0"写进去。
        if (request.Mass > 0.0f)
            rigidBody.Mass = request.Mass;

        rigidBody.LinearDamping = std::max(request.LinearDamping, 0.0f);
        rigidBody.AngularDamping = std::max(request.AngularDamping, 0.0f);
        rigidBody.GravityFactor = request.GravityFactor;
        rigidBody.AllowSleep = request.AllowSleep;
        rigidBody.ContinuousCollision = request.ContinuousCollision;
        rigidBody.Friction = request.Friction;
        rigidBody.Restitution = request.Restitution;
        rigidBody.LockLinearX = request.LockLinearX;
        rigidBody.LockLinearY = request.LockLinearY;
        rigidBody.LockLinearZ = request.LockLinearZ;
        rigidBody.LockAngularX = request.LockAngularX;
        rigidBody.LockAngularY = request.LockAngularY;
        rigidBody.LockAngularZ = request.LockAngularZ;
        rigidBody.Enabled = request.Enabled;
    }

    void XJEditorSceneService::UpdateCollider(XJScene& scene, const XJEditorUpdateColliderRequest& request)
    {
        XJEntity* entity = FindEntityById(scene, request.EntityId);
        if (!entity || !entity->IsValid())
            return;

        if (!entity->HasComponent<XJColliderComponent>())
            return;

        auto& collider = entity->GetComponent<XJColliderComponent>();
        std::vector<XJColliderShape> next;
        next.reserve(request.Shapes.size());
        std::unordered_set<uint32_t> ids;

        const auto finite3 = [](const glm::vec3& v) 
        {
            return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
        };
        for (const auto& v : request.Shapes) 
        {
            if (!v.ShapeId || !ids.insert(v.ShapeId).second || (!next.empty() && next.front().IsSensor != v.IsSensor))
                return;

            const auto old = std::find_if(collider.Shapes.begin(), collider.Shapes.end(),
                [&](const auto& s) { return s.ShapeId == v.ShapeId; });

            XJColliderShape s = old != collider.Shapes.end() ? *old : XJColliderShape{};
            if (v.UsesRenderMesh) {
                if ((!s.bUseRenderMesh && !entity->HasComponent<XJSurfaceMaterialComponent>()) ||
                    !finite3(v.LocalPosition) || !finite3(v.LocalEuler)) return;
                s.Type = XJColliderShapeType::TriangleMesh;
                s.LocalPosition=v.LocalPosition; s.LocalEulerDegrees=v.LocalEuler;
            } else if (v.Type < 0 || v.Type > 2)
            {
                if (old == collider.Shapes.end() || static_cast<int>(old->Type) != v.Type) return;
            } 
            else 
            {
                if (!finite3(v.LocalPosition) || !finite3(v.LocalEuler)) return;
                if (v.Type == 0 && (!finite3(v.Size) || v.Size.x <= 0 || v.Size.y <= 0 || v.Size.z <= 0)) return;
                if (v.Type != 0 && !(std::isfinite(v.Radius) && v.Radius > 0)) return;
                if (v.Type == 2 && !(std::isfinite(v.HalfHeight) && v.HalfHeight > 0)) return;
                s.Type = static_cast<XJColliderShapeType>(v.Type);
                s.LocalPosition = v.LocalPosition; s.LocalEulerDegrees = v.LocalEuler;
                s.Size = v.Size; s.Radius = v.Radius; s.HalfHeight = v.HalfHeight;
            }
            s.ShapeId = v.ShapeId; s.IsSensor = v.IsSensor;
            s.bUseRenderMesh = v.UsesRenderMesh;
            next.push_back(std::move(s));
        }
        collider.Shapes.swap(next);
        collider.LayerId = request.LayerId <= 32 ? request.LayerId : collider.LayerId;
    }

    XJEditorEntityId XJEditorSceneService::CreateEmptyEntity(XJScene& scene, const std::string& name, XJEditorEntityId parentId)
    {
        XJEntity* parent = nullptr;
        if (parentId != XJ_INVALID_EDITOR_ENTITY_ID)
        {
            parent = FindEntityById(scene, parentId);
            if (!parent)
                return XJ_INVALID_EDITOR_ENTITY_ID;
        }

        auto* entity = scene.CreateEntity(name.empty() ? "Empty Entity" : name);
        if (!entity)
            return XJ_INVALID_EDITOR_ENTITY_ID;

        if (parent)
            parent->XJAddChild(entity);

        return static_cast<XJEditorEntityId>(entity->XJGetUUID());
    }

    bool XJEditorSceneService::AddComponent(XJScene& scene, XJEditorEntityId entityId, XJEditorComponentType componentType, const XJAssetRef& sourceScene)
    {
        XJEntity* entity = FindEntityById(scene, entityId);

        if(!entity || !entity->IsValid())
            return false;
        
        switch (componentType)
        {
            case XJEditorComponentType::Transform:
            {
                if (entity->HasComponent<XJTransformComponent>())
                    return false;

                auto& transform = entity->AddComponent<XJTransformComponent>();
                transform.SetLocalTRSEuler({0, 0, 0}, {0, 0, 0}, {1, 1, 1});
                return true;
            }

            case XJEditorComponentType::Camera://添加摄像机也要添加transform
            {
                if (entity->HasComponent<XJCameraComponent>())
                    return false;

                if (!entity->HasComponent<XJTransformComponent>())
                {
                    auto& transform = entity->AddComponent<XJTransformComponent>();
                    transform.SetLocalTRSEuler({0, 0, 0}, {0, 0, 0}, {1, 1, 1});
                }

                auto& camera = entity->AddComponent<XJCameraComponent>();
                camera.XJSetFov(60.0f);
                camera.XJSetNear(0.1f);
                camera.XJSetFar(100.0f);
                return true;
            }

            case XJEditorComponentType::SceneAssetRef:
            {
                if (entity->HasComponent<XJSceneAssetRefComponent>())
                    return false;

                auto& sceneRef = entity->AddComponent<XJSceneAssetRefComponent>();
                sceneRef.SourceScene = sourceScene;
                sceneRef.SourceEntity = entity->XJGetUUID();
                return true;
            }

            case XJEditorComponentType::Light://添加灯光也要添加transform
            {
                if(entity->HasComponent<XJLightComponent>())
                    return false;

                if(!entity->HasComponent<XJTransformComponent>())
                {
                    auto& transform = entity->AddComponent<XJTransformComponent>();
                    transform.SetLocalTRSEuler({0, 0, 0}, {0, 0, 0}, {1, 1, 1});
                }
                entity->AddComponent<XJLightComponent>();
                return true;
            }

            case XJEditorComponentType::Script:
            {
                if (entity->HasComponent<XJScriptComponent>())
                    return false;
                entity->AddComponent<XJScriptComponent>();
                return true;
            }
            
            case XJEditorComponentType::CharacterController:
                if (entity->HasComponent<XJCharacterControllerComponent>() || entity->HasComponent<XJRigidBodyComponent>())
                    return false;
                entity->AddComponent<XJCharacterControllerComponent>();
                return true;

            case XJEditorComponentType::RigidBody:
            {
                if (entity->HasComponent<XJRigidBodyComponent>() || entity->HasComponent<XJCharacterControllerComponent>())
                    return false;

                // 默认 Dynamic + 1kg，这是"加了就想看到它掉下来"的直觉预期。
                auto& rigidBody = entity->AddComponent<XJRigidBodyComponent>();
                rigidBody.MotionType = XJMotionType::Dynamic;
                rigidBody.Mass = 1.0f;
                rigidBody.Enabled = true;
                return true;
            }

            case XJEditorComponentType::Collider:
            {
                if (entity->HasComponent<XJColliderComponent>())
                    return false;

                // 默认给一个 0.5m 半长的 Box，加完立刻可用，
                // 不需要用户先去填形状列表才不会报错。
                auto& collider = entity->AddComponent<XJColliderComponent>();

                XJColliderShape shape;
                shape.ShapeId = 1;          // 非 0，方便后续 UI 引用
                shape.Type = XJColliderShapeType::Box;
                shape.Size = glm::vec3(0.5f);
                shape.IsSensor = false;

                collider.Shapes.push_back(shape);
                return true;
            }

            case XJEditorComponentType::PhysicsJoint:
            {
                if (entity->HasComponent<XJPhysicsJointComponent>()) return false;
                    EnsureTransformComponent(*entity);

                entity->AddComponent<XJPhysicsJointComponent>(); // OtherEntity 初始为 0
                return true;
            }
            default:
                return false;
        }
    }

    bool XJEditorSceneService::DeleteComponent(XJScene& scene, XJEditorEntityId entityId, XJEditorComponentType componentType)
    {
        XJEntity* entity = FindEntityById(scene, entityId);

        if(!entity || !entity->IsValid())
            return false;

        switch(componentType)
        {
            case XJEditorComponentType::Transform:
            {
                if (entity->HasComponent<XJModelInstanceComponent>())
                    return false; // 模型实例根必须有 Transform

                if(!entity->HasComponent<XJTransformComponent>())
                    return false;

                entity->RemoveComponent<XJTransformComponent>();
                return true;
            }
            case XJEditorComponentType::Camera:
            {
                if(!entity->HasComponent<XJCameraComponent>())
                    return false;

                entity->RemoveComponent<XJCameraComponent>();
                    return true;
            }
            case XJEditorComponentType::MeshRenderer:
            {
                bool removed = false;//移除模型也要移除材质
                if (entity->HasComponent<XJModelInstanceComponent>())
                {
                    XJSceneInstantiator::RemoveModelRenderer(scene, *entity);
                    removed = true;
                }

                if(entity->HasComponent<XJMeshAssetRefComponent>())
                {
                    entity->RemoveComponent<XJMeshAssetRefComponent>();
                    removed = true;
                }

                if(entity->HasComponent<XJMaterialAssetRefComponent>())
                {
                    entity->RemoveComponent<XJMaterialAssetRefComponent>();
                    removed = true;
                }

                if(entity->HasComponent<XJSurfaceMaterialComponent>())
                {
                   entity->RemoveComponent<XJSurfaceMaterialComponent>();
                   removed = true;
                }

                return removed;
            }
            case XJEditorComponentType::SceneAssetRef:
            {
                if(!entity->HasComponent<XJSceneAssetRefComponent>())
                    return false;

                entity->RemoveComponent<XJSceneAssetRefComponent>();
                    return true;
            }
            case XJEditorComponentType::Light:
            {
                if(!entity->HasComponent<XJLightComponent>())
                    return false;

                entity->RemoveComponent<XJLightComponent>();
                    return true;
            }

            case XJEditorComponentType::Script:
            {
                if (!entity->HasComponent<XJScriptComponent>())
                    return false;
                entity->RemoveComponent<XJScriptComponent>();
                return true;
            }

            case XJEditorComponentType::CharacterController:
                if (!entity->HasComponent<XJCharacterControllerComponent>())
                    return false;
                entity->RemoveComponent<XJCharacterControllerComponent>();
                return true;

            case XJEditorComponentType::RigidBody:
            {
                if (!entity->HasComponent<XJRigidBodyComponent>())
                    return false;

                entity->RemoveComponent<XJRigidBodyComponent>();
                return true;
            }

            case XJEditorComponentType::Collider:
            {
                if (!entity->HasComponent<XJColliderComponent>())
                    return false;

                entity->RemoveComponent<XJColliderComponent>();
                return true;
            }

            case XJEditorComponentType::PhysicsJoint:
            {
                if (!entity->HasComponent<XJPhysicsJointComponent>()) return false;
                entity->RemoveComponent<XJPhysicsJointComponent>();
                return true;
            }

            default:
                return false;
        }
    }

    bool XJEditorSceneService::AddScriptSlot(
        XJScene& scene,
        XJEditorEntityId entityId,
        XJAssetHandle scriptAsset,
        XJAssetRegistry& assetRegistry)
    {
        XJEntity* entity = FindEntityById(scene, entityId);
        if (!entity || !entity->IsValid() || !entity->HasComponent<XJScriptComponent>())
            return false;
        const auto meta = assetRegistry.GetMeta(scriptAsset);
        if (!meta || meta->Type != XJAssetType::Script)
            return false;
        auto& component = entity->GetComponent<XJScriptComponent>();
        return component.AddSlot({scriptAsset, XJAssetType::Script}) != nullptr;
    }

    bool XJEditorSceneService::RemoveScriptSlot(
        XJScene& scene,
        XJEditorEntityId entityId,
        uint64_t slotId)
    {
        XJEntity* entity = FindEntityById(scene, entityId);
        if (!entity || !entity->IsValid() || !entity->HasComponent<XJScriptComponent>() || slotId == 0)
            return false;
        return entity->GetComponent<XJScriptComponent>().RemoveSlot(XJUUID{slotId});
    }

    bool XJEditorSceneService::SetScriptSlotEnabled(
        XJScene& scene,
        XJEditorEntityId entityId,
        uint64_t slotId,
        bool enabled)
    {
        XJEntity* entity = FindEntityById(scene, entityId);
        if (!entity || !entity->IsValid() || !entity->HasComponent<XJScriptComponent>() || slotId == 0)
            return false;
        return entity->GetComponent<XJScriptComponent>().SetSlotEnabled(XJUUID{slotId}, enabled);
    }

    bool XJEditorSceneService::AddMeshRendererComponent(XJScene& scene, XJEditorEntityId entityId, XJAssetHandle defaultMeshAsset, XJAssetRegistry& assetRegistry, XJSceneInstantiateContext& instantiateContext, const std::shared_ptr<XJTexture>& defaultTexture, const std::shared_ptr<XJSampler>& defaultSampler)
    {
        XJEntity* entity = FindEntityById(scene, entityId);
        if(!entity || !entity->IsValid())
            return false;

        if(entity->HasAnyComponent<XJModelInstanceComponent, XJMeshAssetRefComponent>())
            return false;
        
        if(!IsValidMeshAsset(assetRegistry, defaultMeshAsset))
            return false;

        EnsureTransformComponent(*entity);
        if (!RebuildSurfaceMeshRenderData(*entity, defaultMeshAsset, assetRegistry, instantiateContext, defaultTexture, defaultSampler))
        {
            return false;
        }

        auto& meshRef = entity->AddComponent<XJMeshAssetRefComponent>();
        meshRef.Mesh = XJAssetRef{ defaultMeshAsset, XJAssetType::Mesh };

        return true;
    }

    bool XJEditorSceneService::SetMeshRendererMesh(XJScene& scene, XJEditorEntityId entityId, XJAssetHandle meshAsset, XJAssetRegistry& assetRegistry, XJSceneInstantiateContext& instantiateContext, const std::shared_ptr<XJTexture>& defaultTexture, const std::shared_ptr<XJSampler>& defaultSampler)
    {
         XJEntity* entity = FindEntityById(scene, entityId);
        if (!entity || !entity->IsValid())
            return false;

        const auto source = RendererSource(*entity);
        if (!source.IsValid() || source.Handle == meshAsset)
            return false;

        const auto meta = assetRegistry.GetMeta(meshAsset);
        if (!meta) return false;
        if (meta->Type == XJAssetType::Model)
        {
            XJAssetRef material;
            if (source.Type == XJAssetType::Model)
                material = entity->GetComponent<XJModelInstanceComponent>().Material;
            else if (entity->HasComponent<XJMaterialAssetRefComponent>())
            {
                const auto& refs = entity->GetComponent<XJMaterialAssetRefComponent>().Materials;
                if (!refs.empty()) material = refs.front();
            }
            instantiateContext.Registry = &assetRegistry;
            instantiateContext.DefaultTexture = defaultTexture;
            instantiateContext.DefaultSampler = defaultSampler;
            return XJSceneInstantiator::SetModelRenderer(scene, *entity, {meshAsset, meta->Type}, material, instantiateContext);
        }
        if (meta->Type != XJAssetType::Mesh)
            return false;

        if (source.Type == XJAssetType::Model)
            entity->AddComponent<XJMaterialAssetRefComponent>().Materials = {entity->GetComponent<XJModelInstanceComponent>().Material};
        if (!RebuildSurfaceMeshRenderData(*entity, meshAsset, assetRegistry, instantiateContext, defaultTexture, defaultSampler))
        {
            if (source.Type == XJAssetType::Model) entity->RemoveComponent<XJMaterialAssetRefComponent>();
            return false;
        }

        if (source.Type == XJAssetType::Model)
            XJSceneInstantiator::RemoveModelRenderer(scene, *entity);
        auto& meshRef = entity->HasComponent<XJMeshAssetRefComponent>()
            ? entity->GetComponent<XJMeshAssetRefComponent>() : entity->AddComponent<XJMeshAssetRefComponent>();
        meshRef.Mesh = XJAssetRef{ meshAsset, XJAssetType::Mesh };

        return true;
    }

    bool XJEditorSceneService::SetMeshRendererMaterial(XJScene& scene, XJEditorEntityId entityId, uint32_t slotIndex, XJAssetHandle materialAsset, XJAssetRegistry& assetRegistry, XJSceneInstantiateContext& instantiateContext, const std::shared_ptr<XJTexture>& defaultTexture, const std::shared_ptr<XJSampler>& defaultSampler) 
    {
        if (slotIndex >= kMaxMaterialSlotCount)
            return false;

        XJEntity* entity = FindEntityById(scene, entityId);
        if (!entity || !entity->IsValid())
            return false;

        if (entity->HasComponent<XJModelInstanceComponent>())
        {
            if (slotIndex != 0 || !IsValidMaterialAsset(assetRegistry, materialAsset)) return false;
            return XJSceneInstantiator::SetModelRenderer(scene, *entity, RendererSource(*entity),
                {materialAsset, XJAssetType::Material}, instantiateContext);
        }
        if (!entity->HasComponent<XJMeshAssetRefComponent>())
            return false;

        if (!IsValidMaterialAsset(assetRegistry, materialAsset))
            return false;

        const auto& meshRef = entity->GetComponent<XJMeshAssetRefComponent>();
        if (!meshRef.Mesh.IsValid())
            return false;

        if (!entity->HasComponent<XJMaterialAssetRefComponent>())
            entity->AddComponent<XJMaterialAssetRefComponent>();

        auto& materialRef = entity->GetComponent<XJMaterialAssetRefComponent>();

        if (materialRef.Materials.size() <= slotIndex)
            materialRef.Materials.resize(static_cast<size_t>(slotIndex) + 1);

        XJAssetRef oldMaterial = materialRef.Materials[slotIndex];//材质插槽

        materialRef.Materials[slotIndex] = XJAssetRef{ materialAsset, XJAssetType::Material };

        if (!RebuildSurfaceMeshRenderData(*entity, meshRef.Mesh.Handle, assetRegistry, instantiateContext, defaultTexture, defaultSampler))
        {
            materialRef.Materials[slotIndex] = oldMaterial;
            RebuildSurfaceMeshRenderData(*entity, meshRef.Mesh.Handle, assetRegistry, instantiateContext, defaultTexture, defaultSampler);

            return false;
        }

        return true;
    }
    bool XJEditorSceneService::ResetMeshRendererMaterialToDefault(XJScene& scene, XJEditorEntityId entityId, uint32_t slotIndex, XJAssetRegistry& assetRegistry, XJSceneInstantiateContext& instantiateContext, const std::shared_ptr<XJTexture>& defaultTexture, const std::shared_ptr<XJSampler>& defaultSampler)
    {
        XJEntity* entity = FindEntityById(scene, entityId);
        if (!entity || !entity->IsValid())
            return false;

        if (entity->HasComponent<XJModelInstanceComponent>())
            return slotIndex == 0 && XJSceneInstantiator::SetModelRenderer(scene, *entity, RendererSource(*entity), {}, instantiateContext);

        if (!entity->HasComponent<XJMeshAssetRefComponent>())
            return false;

        const auto& meshRef = entity->GetComponent<XJMeshAssetRefComponent>();
        if (!meshRef.Mesh.IsValid())
            return false;

        if (!entity->HasComponent<XJMaterialAssetRefComponent>())
            return false;

        auto& materialRef = entity->GetComponent<XJMaterialAssetRefComponent>();

        if (slotIndex >= materialRef.Materials.size())
            return false;

        XJAssetRef oldMaterial = materialRef.Materials[slotIndex];

        materialRef.Materials[slotIndex] = {};

        if (!RebuildSurfaceMeshRenderData(*entity, meshRef.Mesh.Handle, assetRegistry, instantiateContext, defaultTexture, defaultSampler))
        {
            materialRef.Materials[slotIndex] = oldMaterial;
            RebuildSurfaceMeshRenderData(*entity, meshRef.Mesh.Handle, assetRegistry, instantiateContext, defaultTexture, defaultSampler);

            return false;
        }

        return true;
    }

    bool XJEditorSceneService::SetMaterialParameter( XJScene& scene, XJEditorEntityId entityId, uint32_t slotIndex, XJAssetHandle materialAsset, const std::string& parameterName, const XJEditorMaterialParameterValue& value,
                            XJAssetRegistry& assetRegistry, XJSceneInstantiateContext& instantiateContext, const std::shared_ptr<XJTexture>& defaultTexture, const std::shared_ptr<XJSampler>& defaultSampler)
    {
        (void)instantiateContext;
 
        if(materialAsset == 0 || parameterName.empty())
            return false;

        XJEntity* entity = FindEntityById(scene, entityId);
        if(!entity || !entity->IsValid())
            return false;

        auto meta = assetRegistry.GetMeta(materialAsset);
        if(!meta || meta->Type != XJAssetType::Material)
            return false;

        auto material = XJMaterialImporter::ImportMaterial(meta->SourcePath.string());
        if(!material)
            return false;

        material->mHandle = meta->Handle;
        material->mName = meta->Name;
        material->mPath = meta->SourcePath;
        material->SetParameterOverride(parameterName, ToRuntimeMaterialParameterValue(value));

        if (!XJMaterialAssetSerializer::SaveToFile(*material, meta->SourcePath))
            return false;

        // 编辑器刚修改了材质，主动失效 Inspector 快照，不依赖文件系统时间戳精度。
        InvalidateMaterialInspectorCacheEntry(materialAsset);

        if (auto* runtimeMaterial = InspectorMaterial(scene, *entity, slotIndex))
        {
            const auto runtimeValue = ToRuntimeMaterialParameterValue(value);
            if (const auto* texture = std::get_if<XJAssetHandle>(&runtimeValue))
                ApplyRuntimeMaterialTextureParameter(*runtimeMaterial, parameterName, *texture, defaultTexture, defaultSampler);
            else
                runtimeMaterial->SetParameterValue(parameterName, runtimeValue);
        }
        return true;
    }
    
    bool XJEditorSceneService::ResetMaterialParameter(XJScene& scene, XJEditorEntityId entityId, uint32_t slotIndex, XJAssetHandle materialAsset, const std::string& parameterName,
                            XJAssetRegistry& assetRegistry, XJSceneInstantiateContext& instantiateContext, const std::shared_ptr<XJTexture>& defaultTexture, const std::shared_ptr<XJSampler>& defaultSampler)
    {   
        (void)instantiateContext;
        

        if(materialAsset == 0 || parameterName.empty())
        {
            return false;
        }

        XJEntity* entity = FindEntityById(scene, entityId);
        if(!entity || !entity->IsValid())
            return false;

        auto meta = assetRegistry.GetMeta(materialAsset);
        if(!meta || meta->Type != XJAssetType::Material)
            return false;
        
        auto material = XJMaterialImporter::ImportMaterial(meta->SourcePath.string());
        if(!material)
            return false;

        material->mHandle = meta->Handle;
        material->mName = meta->Name;
        material->mPath = meta->SourcePath;

        material->ClearParameterOverride(parameterName);

        auto shaderAsset = XJShaderAssetSerializer::LoadFromFile(material->ShaderPath);
        if(shaderAsset)
        {
            if(const XJParameterDef* def = shaderAsset->Schema.FindParameter(parameterName))
                material->Parameters[parameterName] = def->DefaultValue;
        }

        if(!XJMaterialAssetSerializer::SaveToFile(*material, meta->SourcePath))
            return false;

        // Reset 也会改写 .xjmat，下一次 ViewModel 刷新必须重新生成参数快照。
        InvalidateMaterialInspectorCacheEntry(materialAsset);

        auto* runtimeMaterial = InspectorMaterial(scene, *entity, slotIndex);
        const auto* def = shaderAsset ? shaderAsset->Schema.FindParameter(parameterName) : nullptr;
        if (runtimeMaterial && def)
        {
            if (const auto* texture = std::get_if<XJAssetHandle>(&def->DefaultValue))
                ApplyRuntimeMaterialTextureParameter(*runtimeMaterial, parameterName, *texture, defaultTexture, defaultSampler);
            else
                runtimeMaterial->SetParameterValue(parameterName, def->DefaultValue);
        }
        return true;

    }


    bool XJEditorSceneService::ReadGizmoTransform(XJScene& scene, XJEditorEntityId entityId, XJGizmoTransformSnapshot& snapshot)
    {
        auto* entity = FindEntityById(scene, entityId);

        if (!entity || !entity->IsValid() || !entity->HasComponent<XJTransformComponent>())
            return false;
        

        const auto& transform = entity->GetComponent<XJTransformComponent>();

        XJGizmoTransformSnapshot candidate;

        candidate.EntityId = entityId;
        candidate.StructureRevision = scene.GetStructureRevision();

        candidate.LocalPosition = transform.GetLocalPosition();
        candidate.LocalRotation = transform.GetLocalRotation();
        candidate.LocalScale = transform.GetLocalScale();

        if (transform.ReadWorldPosition(
                candidate.WorldPosition) !=
                XJTransformStatus::Success ||
            transform.ReadWorldRotation(
                candidate.WorldRotation) !=
                XJTransformStatus::Success ||
            transform.ReadLossyWorldScale(
                candidate.WorldScale) !=
                XJTransformStatus::Success)
        {
            return false;
        }

        auto* parent = entity->XJGetParent();

        candidate.ParentId = parent ? static_cast<uint64_t>(parent->XJGetUUID()) : 0;

        // 最近一个带 Transform 的祖先，
        // 其 WorldState 已包含更上层的全部变换。
        for (auto* node = parent;
             node;
             node = node->XJGetParent())
        {
            auto* ancestor =
                dynamic_cast<XJEntity*>(node);

            if (!ancestor)
                continue;

            if (!ancestor->IsValid())
                return false;

            if (!ancestor->HasComponent<XJTransformComponent>())
                continue;

            XJTransformWorldState parentState;

            if (ancestor->GetComponent<XJTransformComponent>()
                    .EvaluateWorld(parentState) !=
                XJTransformStatus::Success)
            {
                return false;
            }

            candidate.ParentMatrix = parentState.Matrix;
            candidate.ParentRotation = parentState.Rotation;

            break;
        }

        snapshot = candidate;
        return true;
    }

    bool XJEditorSceneService::RestoreGizmoTransform(XJScene& scene, const XJGizmoTransformSnapshot& snapshot)
    {
        auto* entity = FindEntityById(scene, snapshot.EntityId);

        if (!entity || !entity->IsValid() || !entity->HasComponent<XJTransformComponent>())
            return false;
    
        return
            entity->GetComponent<XJTransformComponent>()
                .SetLocalTRS(
                    glm::dvec3(snapshot.LocalPosition),
                    glm::dquat(snapshot.LocalRotation),
                    glm::dvec3(snapshot.LocalScale)) ==
            XJTransformStatus::Success;
    }

    XJEditorTransformEditResult XJEditorSceneService::ApplyGizmoPreview(XJScene& scene, XJEditorEntityId entityId, const XJGizmoPreviewValue& value)
    {
        using Outcome = XJEditorTransformEditOutcome;
        using Operation = XJTransformGizmoOperation;
        using Space = XJEditorTransformSpace;

        if (!IsValidTransformSpace(value.Space))
        {
            return {
                Outcome::Rejected,
                "Invalid Gizmo coordinate space."
            };
        }

        auto* entity = FindEntityById(scene, entityId);

        if (!entity || !entity->IsValid() || !entity->HasComponent<XJTransformComponent>())
        {
            return {
                Outcome::Rejected,
                "The Gizmo target has no valid Transform."
            };
        }

        auto& transform = entity->GetComponent<XJTransformComponent>();
        auto candidate = transform;

        XJTransformStatus status =  XJTransformStatus::InvalidArgument;

        switch (value.Operation)
        {
            case Operation::Move:
            {
                status =
                    value.Space == Space::World
                        ? candidate.TrySetWorldPosition(value.Position)
                        : candidate.SetLocalPosition(value.Position);

                break;
            }

            case Operation::Rotate:
            {
                // 不经过 Euler。
                status =
                    value.Space == Space::World
                        ? candidate.TrySetWorldRotation(value.Rotation)
                        : candidate.SetLocalRotation(value.Rotation);

                break;
            }

            case Operation::Scale:
            {
                status =
                    value.Space == Space::World
                        ? candidate.TrySetWorldScale(value.Scale)
                        : candidate.SetLocalScale(value.Scale);

                break;
            }

            default:
                break;
        }

        if (status != XJTransformStatus::Success)
        {
            return {
                Outcome::Rejected,
                DescribeTransformFailure(status)
            };
        }

        if (candidate.GetLocalPosition() ==
                transform.GetLocalPosition() &&
            candidate.GetLocalRotation() ==
                transform.GetLocalRotation() &&
            candidate.GetLocalScale() ==
                transform.GetLocalScale())
        {
            return {Outcome::Unchanged, {}};
        }

        status = transform.SetLocalTRS(
            glm::dvec3(candidate.GetLocalPosition()),
            glm::dquat(candidate.GetLocalRotation()),
            glm::dvec3(candidate.GetLocalScale()));

        if (status != XJTransformStatus::Success)
        {
            return {
                Outcome::Rejected,
                DescribeTransformFailure(status)
            };
        }

        return {Outcome::Applied, {}};
    }

    bool XJEditorSceneService::UpdateJoint(XJScene& scene, const XJEditorUpdateJointRequest& r) 
    {
        auto* a = FindEntityById(scene, r.EntityId);

        if (!a || !a->HasComponent<XJPhysicsJointComponent>()) 
        {
            return false;
        }

        auto& joint = a->GetComponent<XJPhysicsJointComponent>();

        if (joint.XJGetUUID() != r.ComponentId) 
            return false;

        const auto& s = r.Settings;
        const char* why = s.Error();

        if (s.OtherEntity != 0) 
        {
            auto* b = FindEntityById(scene, static_cast<uint64_t>(s.OtherEntity));
            if (!b || b == a || b->HasComponent<XJGeneratedModelNodeComponent>())
                why = "target missing, generated, or identical to owner";
        }

        if (why) 
        {
            spdlog::warn("Joint edit rejected: A={} B={}: {}", r.EntityId,
                         static_cast<uint64_t>(s.OtherEntity), why);
            return false;
        }
        joint.Settings = s; // 保留组件本身，也保留它的 UUID
        return true;
    }
}
