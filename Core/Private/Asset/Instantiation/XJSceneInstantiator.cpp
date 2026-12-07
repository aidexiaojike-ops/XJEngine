#include "Asset/Instantiation/XJSceneInstantiator.h"
#include "Asset/Importer/XJMaterialImporter.h"
#include "Asset/XJAssetRegistry.h"
#include "Asset/Loader/XJMeshAssetLoader.h"
#include "Asset/Loader/XJScriptAssetLoader.h"
#include "Asset/XJScriptAsset.h"
#include "Asset/Loader/XJModelAssetLoader.h"
#include "Asset/XJModelAsset.h"

#include "ECS/Component/Material/XJSurfaceMaterialComponent.h"
#include "ECS/Component/XJCameraComponent.h"
#include "ECS/Component/XJSceneAssetComponents.h"
#include "ECS/Component/XJTransformComponent.h"
#include "ECS/Component/XJLightComponent.h"
#include "ECS/Component/XJScriptComponent.h"
#include "ECS/Component/XJColliderComponent.h"
#include "ECS/Component/XJRigidBodyComponent.h"
#include "ECS/Component/XJCharacterControllerComponent.h"
#include "ECS/Component/XJPhysicsJointComponent.h"
#include "ECS/XJEntity.h"
#include "ECS/XJScene.h"
#include "Render/Resource/XJMaterialFactory.h"
#include "Render/Resource/XJMeshFactory.h"
#include "Render/Resource/XJMesh.h"

#include <spdlog/spdlog.h>
#include <stdexcept>
#include <utility>

#include <exception>
#include <unordered_map>
#include <unordered_set>

#include <algorithm>

namespace XJ
{

    namespace
    {
        enum class HierarchyVisitState
        {
            Visiting,
            Visited
        };

        std::shared_ptr<XJSurfaceMaterial> CreateMaterialForSlot(const std::vector<XJAssetRef>& materials, uint32_t slotIndex, XJSceneInstantiateContext& ctx)
        {
            XJMaterialFactory* factory = XJMaterialFactory::GetInstance();

             // 槽位不存在或引用为空，才允许使用默认材质。
            if(slotIndex >= materials.size() || !materials[slotIndex].IsValid())
            {
                std::shared_ptr<XJSurfaceMaterial> defaultMaterial;
                if(ctx.MaterialPolicy == XJSceneMaterialPolicy::IsolatedScene)
                {
                    if(!ctx.SceneDefaultMaterial)
                    {
                        ctx.SceneDefaultMaterial = factory->CreateDefaultMaterial(ctx.DefaultTexture, ctx.DefaultSampler);
                    }
                    defaultMaterial = ctx.SceneDefaultMaterial;
                }
                else
                {
                    defaultMaterial = factory->GetOrCreateDefaultMaterial(ctx.DefaultTexture, ctx.DefaultSampler);
                }

                return defaultMaterial && defaultMaterial->HasRuntimeParameterBlock()
                    ? defaultMaterial
                    : nullptr;
            }

            const XJAssetRef& materialRef = materials[slotIndex];
            // 本次 Scene 内先复用已经准备好的实例。
            auto cached = ctx.SceneMaterialCache.find(materialRef.Handle);

            if(cached != ctx.SceneMaterialCache.end())
                return cached->second;
            
            if(!ctx.Registry)
                return nullptr;
            
            auto meta = ctx.Registry->GetMeta(materialRef.Handle);

            if(!meta || meta->Type != XJAssetType::Material)
            {
                spdlog::error(
                    "Material load failed: invalid handle={}.",
                    materialRef.Handle);
                return nullptr;
            }

            auto materialAsset = XJMaterialImporter::ImportMaterial(meta->SourcePath.string());

            if (!materialAsset)
            {
                spdlog::error(
                    "Material load failed: '{}'.",
                    meta->SourcePath.string());
                return nullptr;
            }

            materialAsset->mHandle = meta->Handle;
            materialAsset->mName = meta->Name;
            materialAsset->mPath = meta->SourcePath;



            std::shared_ptr<XJSurfaceMaterial> material;

            if (ctx.MaterialPolicy == XJSceneMaterialPolicy::IsolatedScene)
            {
                material = factory->CreateFromAsset(
                    *materialAsset,
                    ctx.DefaultTexture,
                    ctx.DefaultSampler);
            }
            else
            {
                material = factory->GetOrCreateFromAsset(
                    *materialAsset,
                    ctx.DefaultTexture,
                    ctx.DefaultSampler);
            }
        
            if (!material || !material->HasRuntimeParameterBlock())
            {
                spdlog::error(
                    "Material runtime creation failed: '{}'.",
                    meta->SourcePath.string());
                return nullptr;
            }
        
            ctx.SceneMaterialCache[materialRef.Handle] = material;
            
            return material;
        }

        bool HasHierarchyCycleFrom(
            XJUUID uuid,
            const std::unordered_map<XJUUID, XJUUID>& parentByChild,
            std::unordered_map<XJUUID, HierarchyVisitState>& visitStates)
        {
            if (uuid == 0)
                return false;

            auto stateIt = visitStates.find(uuid);
            if (stateIt != visitStates.end())
                return stateIt->second == HierarchyVisitState::Visiting;

            visitStates[uuid] = HierarchyVisitState::Visiting;

            auto parentIt = parentByChild.find(uuid);
            if (parentIt != parentByChild.end())
            {
                if (HasHierarchyCycleFrom(parentIt->second, parentByChild, visitStates))
                    return true;
            }

            visitStates[uuid] = HierarchyVisitState::Visited;
            return false;
        }

        bool HasHierarchyCycle(const XJSceneAsset& asset)
        {
            std::unordered_map<XJUUID, XJUUID> parentByChild;

            for (const auto& ed : asset.Entities)
            {
                if (ed.UUID != 0 && ed.Parent != 0)
                    parentByChild[ed.UUID] = ed.Parent;
            }

            std::unordered_map<XJUUID, HierarchyVisitState> visitStates;
            for (const auto& [child, parent] : parentByChild)
            {
                if (HasHierarchyCycleFrom(child, parentByChild, visitStates))
                    return true;
            }

            return false;
        }

        XJScriptValueType ScriptValueType(const XJScriptValue& value)
        {
            if (std::holds_alternative<bool>(value)) return XJScriptValueType::Bool;
            if (std::holds_alternative<int64_t>(value)) return XJScriptValueType::Int;
            if (std::holds_alternative<double>(value)) return XJScriptValueType::Float;
            return XJGetScriptValueType(value);
        }

        const XJPreparedModel* PrepareModel(const XJAssetRef& ref, XJSceneInstantiateContext& ctx)
        {
            if (!ctx.Registry || !ctx.DefaultTexture || !ctx.DefaultSampler ||
                !ref.IsValid() || ref.Type != XJAssetType::Model ||
                XJAsset::IsRuntimeHandle(ref.Handle))
            {
                spdlog::error("Model prepare: invalid reference or incomplete scene context");
                return nullptr;
            }
        
            const auto meta = ctx.Registry->GetMeta(ref.Handle);
            if (!meta || meta->Type != XJAssetType::Model)
                return nullptr;
            std::error_code ec;
            const auto sourceTime = std::filesystem::last_write_time(meta->SourcePath, ec);
            const auto sourceSize = ec ? 0 : std::filesystem::file_size(meta->SourcePath, ec);
            if (ec)
            {
                spdlog::error("Cannot inspect model '{}': {}", meta->SourcePath.string(), ec.message());
                return nullptr;
            }
            const auto cached = ctx.ModelCache.find(ref.Handle);
            if (cached != ctx.ModelCache.end() && cached->second.SourcePath == meta->SourcePath &&
                cached->second.SourceTime == sourceTime && cached->second.SourceSize == sourceSize)
                return &cached->second;
        
            XJPreparedModel prepared;
            prepared.SourcePath = meta->SourcePath;
            prepared.SourceTime = sourceTime;
            prepared.SourceSize = sourceSize;
            prepared.Asset = XJModelAssetLoader::Load(ref.Handle, *ctx.Registry);
            if (!prepared.Asset)
                return nullptr;
        
            // 沿用 ECS 的实际写入约束。先验证，避免清场之后才发现无法写入。
            for (const auto& node : prepared.Asset->Nodes)
            {
                XJTransformComponent candidate;
                if (candidate.SetLocalTRS(node.Translation, node.Rotation, node.Scale) !=
                    XJTransformStatus::Success)
                {
                    spdlog::error("Model '{}': node '{}' cannot be represented by Transform",
                                  prepared.Asset->mName, node.Name);
                    return nullptr;
                }
            }
        
            prepared.Meshes.reserve(prepared.Asset->Meshes.size());
            for (const auto& geometry : prepared.Asset->Meshes)
            {
                auto mesh = XJMeshFactory::CreateFromAsset(*geometry);
                if (!mesh || !mesh->IsValid() ||
                    mesh->GetSubmeshCount() == 0 || mesh->GetMaterialSlotCount() == 0)
                {
                    spdlog::error("Model '{}': GPU upload failed at mesh {}",
                                  prepared.Asset->mName, prepared.Meshes.size());
                    return nullptr;
                }
                prepared.Meshes.push_back(std::move(mesh));
            }
        
            return &ctx.ModelCache.insert_or_assign(ref.Handle, std::move(prepared)).first->second;
        }

        bool PopulateModel(XJScene& scene, XJEntity& root, const XJPreparedModel& prepared, const std::shared_ptr<XJSurfaceMaterial>& material)
        {
            if (!root.HasComponent<XJTransformComponent>() || !material)
                return false;
        
            std::vector<XJEntity*> created;
            created.reserve(prepared.Asset->Nodes.size());
        
            try
            {
                for (const auto& node : prepared.Asset->Nodes)
                {
                    auto* entity = scene.CreateEntity(node.Name);
                    if (!entity)
                        throw std::runtime_error("could not create node entity");
                
                    // 创建后立刻登记，哪怕还没成功挂到父节点，也能回滚。
                    auto* parent = node.Parent < 0 ? &root : created[node.Parent];
                    created.push_back(entity);
                
                    auto& generated = entity->AddComponent<XJGeneratedModelNodeComponent>();
                    generated.InstanceRoot = root.XJGetUUID();
                
                    auto& transform = entity->AddComponent<XJTransformComponent>();
                    if (transform.SetLocalTRS(node.Translation, node.Rotation, node.Scale) !=
                        XJTransformStatus::Success)
                        throw std::runtime_error("could not apply node transform");
                
                    parent->XJAddChild(entity);
                    if (entity->XJGetParent() != parent)
                        throw std::runtime_error("could not attach model node");
                
                    if (node.Mesh < 0)
                        continue;
                
                    const auto& mesh = prepared.Meshes[node.Mesh];
                    auto& renderer = entity->AddComponent<XJSurfaceMaterialComponent>();
                    for (uint32_t i = 0; i < mesh->GetSubmeshCount(); ++i)
                        renderer.AddMesh(mesh, material, i);
                
                    if (renderer.XJGetMeshCount() != mesh->GetSubmeshCount())
                        throw std::runtime_error("could not assign model submeshes");
                }
                return true;
            }
            catch (const std::exception& e)
            {
                spdlog::error("Model '{}' instance creation failed: {}",
                              prepared.Asset->mName, e.what());
                
                // 父在前、子在后，逆序删除时不会再访问已经被父级递归销毁的指针。
                for (auto it = created.rbegin(); it != created.rend(); ++it)
                    scene.DestroyEntity(*it);
                return false;
            }
        }
    }

    bool XJSceneInstantiator::ValidateAsset(const XJSceneAsset& asset, XJSceneInstantiateContext& ctx)
    {
        std::unordered_set<XJUUID> entityIds;
        std::unordered_set<XJUUID> scriptComponentIds;
        std::unordered_set<XJUUID> rigidBodyComponentIds;
        std::unordered_set<XJUUID> characterComponentIds;
        std::unordered_set<XJUUID> colliderComponentIds;
        entityIds.reserve(asset.Entities.size());

        for (const auto& data : asset.Entities)
        {
            if (!data.ModelInstance)
                continue;
        
            if (!data.HasTransform || !PrepareModel(data.ModelInstance->Model, ctx) ||
                !CreateMaterialForSlot({data.ModelInstance->Material}, 0, ctx))
            {
                spdlog::error("Scene validation: model instance on entity {} could not be prepared",
                              static_cast<uint64_t>(data.UUID));
                return false;
            }
        }

        for(const auto& entityData : asset.Entities)
        {
            if(entityData.UUID == 0)
            {
                spdlog::error("Scene validation failed: entity '{}' has invalid UUID.", entityData.Name);
                return false;
            }

            if(!entityIds.insert(entityData.UUID).second)
            {
                spdlog::error("Scene validation failed: duplicate entity UUID={}.", static_cast<uint64_t>(entityData.UUID));
                return false;
            }

            if (entityData.HasTransform)
            {
                XJTransformComponent candidate;
                if (candidate.SetLocalTRSEuler(glm::dvec3{entityData.Transform.Position},
                    glm::dvec3{entityData.Transform.Rotation}, glm::dvec3{entityData.Transform.Scale}) !=
                    XJTransformStatus::Success)
                {
                    spdlog::error("Scene validation failed: invalid local Transform, entity={}",
                                  static_cast<uint64_t>(entityData.UUID));
                    return false;
                }
            }

            if (entityData.HasScript)
            {
                if (!entityData.Script.Valid || entityData.Script.UUID == 0 ||
                    !scriptComponentIds.insert(entityData.Script.UUID).second)
                {
                    spdlog::error("Scene validation failed: invalid or duplicate ScriptComponent UUID.");
                    return false;
                }
            }

            // 物理组件的 UUID 必须非零且唯一，和 ScriptComponent 的规则一致。
            // 注意：这里只校验"数据完整性"，不校验"配置是否合理"。
            // 例如 Dynamic 质量为 0、六轴全锁，这些是配置问题，
            // 交给 XJPhysicsSystem 在 Play 时拒绝并输出错误，
            // 不能因为配置不合理就让整个场景打不开。
            if (entityData.HasCharacterController && (entityData.HasRigidBody ||
                !entityData.CharacterController.IsValid() || entityData.CharacterControllerUUID == 0 ||
                !characterComponentIds.insert(entityData.CharacterControllerUUID).second))
            {
                spdlog::error("Invalid character controller on entity {}", static_cast<uint64_t>(entityData.UUID));
                return false;
            }
            if (entityData.HasRigidBody)
            {
                if (entityData.RigidBody.UUID == 0 ||
                    !rigidBodyComponentIds.insert(entityData.RigidBody.UUID).second)
                {
                    spdlog::error(
                        "Scene validation failed: invalid or duplicate RigidBodyComponent UUID, entity={}",
                        static_cast<uint64_t>(entityData.UUID));
                    return false;
                }

                // 越界的 motionType 是数据损坏，不是配置问题。
                if (entityData.RigidBody.MotionType < 0 ||
                    entityData.RigidBody.MotionType > 2)
                {
                    spdlog::error(
                        "Scene validation failed: invalid RigidBody motionType={}, entity={}",
                        entityData.RigidBody.MotionType,
                        static_cast<uint64_t>(entityData.UUID));
                    return false;
                }
            }

            if (entityData.HasCollider)
            {
                if (entityData.Collider.LayerId > 32 || entityData.Collider.UUID == 0 ||
                    !colliderComponentIds.insert(entityData.Collider.UUID).second)
                {
                    spdlog::error(
                        "Scene validation failed: invalid or duplicate ColliderComponent UUID, entity={}",
                        static_cast<uint64_t>(entityData.UUID));
                    return false;
                }

                std::unordered_set<uint32_t> shapeIds;
                for (const auto& shape : entityData.Collider.Shapes)
                {
                    if (shape.Type < 0 || shape.Type > static_cast<int>(XJColliderShapeType::HeightField))
                    {
                        spdlog::error(
                            "Scene validation failed: invalid collider shape type={}, entity={}",
                            shape.Type,
                            static_cast<uint64_t>(entityData.UUID));
                        return false;
                    }

                    // ShapeId 允许为 0（老数据），非 0 时必须唯一。
                    if (shape.ShapeId != 0 && !shapeIds.insert(shape.ShapeId).second)
                    {
                        spdlog::error(
                            "Scene validation failed: duplicate collider shapeId={}, entity={}",
                            shape.ShapeId,
                            static_cast<uint64_t>(entityData.UUID));
                        return false;
                    }
                }
            }

        }
        for (const auto& entityData : asset.Entities)
        {
            if (entityData.Parent == 0)
                continue;
        
            if (entityData.Parent == entityData.UUID)
            {
                spdlog::error(
                    "Scene validation failed: entity UUID={} references itself as parent.",
                    static_cast<uint64_t>(entityData.UUID));
                return false;
            }
        
            if (!entityIds.contains(entityData.Parent))
            {
                spdlog::error(
                    "Scene validation failed: entity UUID={} references missing parent UUID={}.",
                    static_cast<uint64_t>(entityData.UUID),
                    static_cast<uint64_t>(entityData.Parent));
                return false;
            }

        }
        if (HasHierarchyCycle(asset))
        {
            spdlog::error(
                "Scene validation failed: "
                "hierarchy contains a cycle.");
            return false;
        }

        if (!asset.ValidateJoints())
            return false;

        XJMeshAssetLoadContext meshLoadContext;
        meshLoadContext.Registry = ctx.Registry;
        meshLoadContext.MeshCache = &ctx.MeshCache;

        for (const auto& entityData : asset.Entities)
        {
            if (!entityData.HasMeshRenderer)
                continue;

            if (!entityData.MeshRenderer.Mesh.IsValid())
            {
                spdlog::error(
                    "Scene validation failed: mesh entity UUID={} has no valid mesh reference.",
                    static_cast<uint64_t>(entityData.UUID));
                return false;
            }

            if (!ctx.Registry ||
                !ctx.DefaultTexture ||
                !ctx.DefaultSampler)
            {
                spdlog::error(
                    "Scene validation failed: mesh instantiation context is incomplete.");
                return false;
            }

            auto meshMeta = ctx.Registry->GetMeta(
                entityData.MeshRenderer.Mesh.Handle);

            if (!meshMeta ||
                meshMeta->Type != XJAssetType::Mesh)
            {
                spdlog::error(
                    "Scene validation failed: invalid mesh handle={}.",
                    entityData.MeshRenderer.Mesh.Handle);
                return false;
            }

            auto mesh = XJMeshAssetLoader::LoadMesh(
                entityData.MeshRenderer.Mesh.Handle,
                meshLoadContext);

            if (!mesh ||
                !mesh->IsValid() ||
                mesh->GetSubmeshCount() == 0 ||
                mesh->GetMaterialSlotCount() == 0)
            {
                spdlog::error(
                    "Scene validation failed: mesh handle={} could not produce valid submeshes.",
                    entityData.MeshRenderer.Mesh.Handle);
                return false;
            }

            for (uint32_t slotIndex = 0;
                 slotIndex < mesh->GetMaterialSlotCount();
                 ++slotIndex)
            {
                // 空槽会创建默认材质；明确引用损坏则返回 nullptr。
                auto material = CreateMaterialForSlot(
                    entityData.MeshRenderer.Materials,
                    slotIndex,
                    ctx);

                if (!material)
                {
                    spdlog::error(
                        "Scene validation failed: entity UUID={}, material slot={}.",
                        static_cast<uint64_t>(entityData.UUID),
                        slotIndex);
                    return false;
                }
            }
        }

        if (ctx.RequireCompiledScripts)
        {
            if (!ctx.Registry)
            {
                spdlog::error("Scene validation failed: script validation requires an asset registry.");
                return false;
            }

            XJScriptAssetLoadContext scriptContext{ctx.Registry, &ctx.ScriptCache};
            for (const auto& entityData : asset.Entities)
            {
                if (!entityData.HasScript)
                    continue;

                for (const auto& slot : entityData.Script.Slots)
                {
                    auto script = XJScriptAssetLoader::LoadScript(slot.Script.Handle, scriptContext);
                    if (!script || !script->IsCompiled())
                    {
                        spdlog::error("Scene validation failed: script handle={} did not compile.",
                                      slot.Script.Handle);
                        return false;
                    }

                    std::unordered_map<uint64_t, const XJScriptBytecodeField*> publicFields;
                    for (const auto& field : script->Module->Fields)
                    {
                        if (field.Access == XJScriptAccess::Public && field.StableId != 0)
                            publicFields[field.StableId] = &field;
                    }

                    for (const auto& [fieldId, value] : slot.FieldOverrides)
                    {
                        const auto field = publicFields.find(fieldId);
                        if (field == publicFields.end() ||
                            ScriptValueType(value) != field->second->Type)
                        {
                            spdlog::error(
                                "Scene validation failed: script handle={} has invalid override fieldId={}.",
                                slot.Script.Handle, fieldId);
                            return false;
                        }
                    }
                }
            }
        }

        return true;
    }

    bool XJSceneInstantiator::Instantiate(const XJSceneAsset& asset, XJScene& outScene, XJSceneInstantiateContext* ctx)
    {
        XJSceneInstantiateContext localCtx;
        if (!ctx)
            ctx = &localCtx;

        ctx->TargetSceneModified = false;

        // 所有资源先写入临时 Context。验证失败时不会污染调用方缓存和 EntityMap。
        XJSceneInstantiateContext preparedContext = *ctx;
        preparedContext.ModelCache.clear();
        preparedContext.EntityMap.clear();
        preparedContext.SceneMaterialCache.clear();
        preparedContext.SceneDefaultMaterial.reset();

        // 必须在清空目标 Scene 之前验证并准备 Mesh/Material。
        if (!ValidateAsset(asset, preparedContext))
            return false;

        // Instantiate 是“用资产重建目标 scene”，不是追加。
        // 追加语义以后应单独提供 AppendInstantiate，避免重复 UUID 生成重复实体。
        preparedContext.TargetSceneModified = true;
        ctx->TargetSceneModified = true;
        outScene.DestroyAllEntity();

        for (const auto& entityData : asset.Entities)
        {
            auto* entity = CreateEntity(entityData, outScene, preparedContext);

            if (!entity)
            {
                spdlog::error(
                    "Scene instantiate failed: entity UUID={} could not be created.",
                    static_cast<uint64_t>(
                        entityData.UUID));

                outScene.DestroyAllEntity();
                preparedContext.EntityMap.clear();
                return false;
            }

            preparedContext.EntityMap[entityData.UUID] = entity;
        }

        if (!ApplyHierarchy(asset, preparedContext))
        {
            spdlog::error(
                "Scene instantiate failed: hierarchy could not be restored.");
            
            outScene.DestroyAllEntity();
            preparedContext.EntityMap.clear();
            return false;
        }

        for (const auto& data : asset.Entities)
        {
            if (!data.ModelInstance)
                continue;
        
            auto* root = preparedContext.EntityMap.at(data.UUID);
            const auto& prepared = preparedContext.ModelCache.at(data.ModelInstance->Model.Handle);
            auto material = CreateMaterialForSlot({data.ModelInstance->Material}, 0, preparedContext);
        
            if (!PopulateModel(outScene, *root, prepared, material))
            {
                outScene.DestroyAllEntity();
                preparedContext.EntityMap.clear();
                return false;
            }
        }

        // EntityMap 只用于本次层级恢复，不能在 Context 中长期保存实体裸指针。
        preparedContext.EntityMap.clear();
        // Scene 和全部资源都成功后，才提交 Context。
        *ctx = std::move(preparedContext);
        return true;
    }

    XJEntity* XJSceneInstantiator::CreateEntity(const XJSceneEntityData& data, XJScene& scene, XJSceneInstantiateContext& ctx)
    {
        auto* entity = scene.CreateEntityWithUUID(data.UUID, data.Name);
        if (!entity)
            return nullptr;
        entity->SetActiveSelf(data.ActiveSelf);

        try
        {
            if (ctx.SourceScene.IsValid())
            {
                auto& source =
                    entity->AddComponent<
                        XJSceneAssetRefComponent>();
            
                source.SourceScene =
                    ctx.SourceScene;
                source.SourceEntity =
                    data.UUID;
            }
        
            if (data.HasTransform)
                ApplyTransform(data, *entity);

            if (data.ModelInstance)
            {
                auto& component = entity->AddComponent<XJModelInstanceComponent>();
                component.Model = data.ModelInstance->Model;
                component.Material = data.ModelInstance->Material;
                if (data.ModelInstance->UUID != 0)
                    component.XJSetUUID(data.ModelInstance->UUID);
            }
        
            if (data.HasMeshRenderer &&
                !ApplyMeshRenderer(
                    data,
                    *entity,
                    ctx))
            {
                scene.DestroyEntity(entity);
                return nullptr;
            }
        
            if (data.HasCamera)
                ApplyCamera(data, *entity);
        
            if (data.HasLight)
                ApplyLight(data, *entity);

            if (data.HasScript && !ApplyScript(data, *entity))
            {
                scene.DestroyEntity(entity);
                return nullptr;
            }

            if (data.HasCharacterController)
            {
                auto& c = entity->AddComponent<XJCharacterControllerComponent>();
                c.XJSetUUID(data.CharacterControllerUUID);
                static_cast<XJCharacterSettings&>(c) = data.CharacterController;
            }
            if(data.HasRigidBody)
                ApplyRigidBody(data, *entity);

            if (data.Joint) 
            {
                auto& c = entity->AddComponent<XJPhysicsJointComponent>();
                c.XJSetUUID(data.Joint->UUID);
                c.Settings = data.Joint->Settings;
            }
            
            if(data.HasCollider)
                ApplyCollider(data, *entity);
            
        }
        catch (const std::exception& exception)
        {
            spdlog::error(
                "Scene entity creation failed: UUID={}, error={}",
                static_cast<uint64_t>(data.UUID),
                exception.what());
            
            scene.DestroyEntity(entity);
            return nullptr;
        }

        return entity;
    }

    XJEntity* XJSceneInstantiator::AppendModelInstance(XJScene& scene, const XJAssetRef& model, const glm::dvec3& position, XJSceneInstantiateContext& ctx)
    {
        XJEntity* root = nullptr;
        try
        {
            const auto* prepared = PrepareModel(model, ctx);
            if (!prepared)
                return nullptr;    

            auto material = CreateMaterialForSlot({}, 0, ctx);
            if (!material)
                return nullptr;    

            root = scene.CreateEntity(prepared->Asset->mName);
            if (!root)
                return nullptr;    

            auto& transform = root->AddComponent<XJTransformComponent>();
            if (transform.SetLocalPosition(position) != XJTransformStatus::Success)
                throw std::invalid_argument("invalid model instance position");    

            root->AddComponent<XJModelInstanceComponent>().Model = model;      

            if (ctx.SourceScene.IsValid())
            {
                auto& ref = root->AddComponent<XJSceneAssetRefComponent>();
                ref.SourceScene = ctx.SourceScene;
                ref.SourceEntity = root->XJGetUUID();
            }      

            if (PopulateModel(scene, *root, *prepared, material))
                return root;
        }
        catch (const std::exception& e)
        {
            spdlog::error("Append model instance failed: {}", e.what());
        }      

        if (root)
            scene.DestroyEntity(root);
        return nullptr;
    }

    static std::vector<XJUUID> GeneratedChildren(XJEntity& root)
    {
        std::vector<XJUUID> ids;
        for (auto* node : root.XJGetChildren())
        {
            auto* child = dynamic_cast<XJEntity*>(node);
            if (child && child->HasComponent<XJGeneratedModelNodeComponent>() &&
                child->GetComponent<XJGeneratedModelNodeComponent>().InstanceRoot == root.XJGetUUID())
                ids.push_back(child->XJGetUUID());
        }
        return ids;
    }

    void XJSceneInstantiator::RemoveModelRenderer(XJScene& scene, XJEntity& root)
    {
        for (auto id : GeneratedChildren(root))
            scene.DestroyEntity(scene.FindEntityByUUID(id));
        root.RemoveComponent<XJModelInstanceComponent>();
    }

    bool XJSceneInstantiator::SetModelRenderer(XJScene& scene, XJEntity& root, XJAssetRef model, XJAssetRef material, XJSceneInstantiateContext& ctx)
    {
        const auto* prepared = PrepareModel(model, ctx);
        if (!prepared) return false;
        auto surface = CreateMaterialForSlot({material}, 0, ctx);
        if (!surface) return false;

        if (root.HasComponent<XJModelInstanceComponent>() &&
            root.GetComponent<XJModelInstanceComponent>().Model.Handle == model.Handle)
        {
            auto renderers = scene.XJGetEcsRegistry().view<XJGeneratedModelNodeComponent, XJSurfaceMaterialComponent>();
            for (auto id : renderers)
            {
                if (renderers.get<XJGeneratedModelNodeComponent>(id).InstanceRoot != root.XJGetUUID()) continue;
                auto& renderer = scene.GetEntity(id)->GetComponent<XJSurfaceMaterialComponent>();
                for (uint32_t i = 0; i < renderer.XJGetMeshCount(); ++i)
                    renderer.SetSlotMaterial(i, surface);
            }
            root.GetComponent<XJModelInstanceComponent>().Material = material;
            return true;
        }

        const auto oldChildren = GeneratedChildren(root);
        if (!PopulateModel(scene, root, *prepared, surface)) return false;

        auto& instance = root.HasComponent<XJModelInstanceComponent>()
            ? root.GetComponent<XJModelInstanceComponent>() : root.AddComponent<XJModelInstanceComponent>();
        instance.Model = model;
        instance.Material = material;
        root.RemoveComponent<XJMeshAssetRefComponent>();
        root.RemoveComponent<XJMaterialAssetRefComponent>();
        root.RemoveComponent<XJSurfaceMaterialComponent>();
        for (auto id : oldChildren)
            scene.DestroyEntity(scene.FindEntityByUUID(id));
        return true;
    }

    //添加代码组件
    bool XJSceneInstantiator::ApplyScript(const XJSceneEntityData& data, XJEntity& entity)
    {
        if (!data.Script.Valid)
            return false;

        auto& component = entity.AddComponent<XJScriptComponent>();
    
        if (data.Script.UUID != 0)
            component.XJSetUUID(
                data.Script.UUID);
            
        for (const auto& source :
             data.Script.Slots)
        {
            XJScriptSlot* slot =
                component.AddSlotWithId(
                    source.SlotId,
                    source.Script,
                    source.Enabled);
                
            if (!slot)
                return false;
                
            for (const auto& [
                     fieldId,
                     value] :
                 source.FieldOverrides)
            {
                if (!component.SetFieldOverride(
                        source.SlotId,
                        fieldId,
                        value))
                {
                    return false;
                }
            }
        }
    
        return true;
    }
    //添加组件

    void XJSceneInstantiator::ApplyTransform(const XJSceneEntityData& data, XJEntity& entity)
    {
        XJTransformComponent* transform = nullptr;

        if (entity.HasComponent<XJTransformComponent>())
            transform = &entity.GetComponent<XJTransformComponent>();
        else
            transform = &entity.AddComponent<XJTransformComponent>();

        auto& t = *transform;

        if (data.Transform.UUID != 0)
            t.XJSetUUID(data.Transform.UUID);

        if (t.SetLocalTRSEuler(glm::dvec3{data.Transform.Position}, glm::dvec3{data.Transform.Rotation},
                              glm::dvec3{data.Transform.Scale}) != XJTransformStatus::Success)
        {
            spdlog::error("Scene instantiate failed: invalid Transform.");
            throw std::invalid_argument("Invalid scene Transform");
        }
    }

    bool XJSceneInstantiator::ApplyMeshRenderer(const XJSceneEntityData& data, XJEntity& entity, XJSceneInstantiateContext& ctx)
    {
        if (data.MeshRenderer.Mesh.IsValid())
        {
            auto& meshRef = entity.AddComponent<XJMeshAssetRefComponent>();
            
            if (data.MeshRenderer.UUID != 0)
                meshRef.XJSetUUID(data.MeshRenderer.UUID);

            meshRef.Mesh = data.MeshRenderer.Mesh;
        }

        if (!data.MeshRenderer.Materials.empty())
        {
            auto& materialRef = entity.AddComponent<XJMaterialAssetRefComponent>();
            materialRef.Materials = data.MeshRenderer.Materials;
        }

        if (!data.MeshRenderer.Mesh.IsValid())
            return false;

        XJMeshAssetLoadContext loadContext;//加载网格资源需要的上下文，包含注册表和缓存等
        loadContext.Registry = ctx.Registry;
        loadContext.MeshCache = &ctx.MeshCache;
        std::shared_ptr<XJMesh> gpuMesh = XJMeshAssetLoader::LoadMesh(data.MeshRenderer.Mesh.Handle, loadContext);

        if (!gpuMesh || !ctx.DefaultTexture || !ctx.DefaultSampler)
            return false;

        auto& comp = entity.AddComponent<XJSurfaceMaterialComponent>();
        comp.ClearMeshes();

        const uint32_t submeshCount = gpuMesh->GetSubmeshCount();
        if(submeshCount == 0)//如果没材质通道 移除material 组件
        {
            spdlog::error(
                "Scene instantiate skipped mesh: "
                "GPU mesh contains no submeshes.");
                    
            entity.RemoveComponent<XJSurfaceMaterialComponent>();
                    
            return false;
        }

        const uint32_t materialSlotCount = gpuMesh->GetMaterialSlotCount();
        if (materialSlotCount == 0)
        {
            spdlog::error("Scene instantiate skipped mesh: GPU mesh contains no material slots.");
            entity.RemoveComponent<XJSurfaceMaterialComponent>();
            return false;
        }

        XJMaterialAssetRefComponent* materialRefs = nullptr;
        if (entity.HasComponent<XJMaterialAssetRefComponent>())
            materialRefs = &entity.GetComponent<XJMaterialAssetRefComponent>();
        else
            materialRefs = &entity.AddComponent<XJMaterialAssetRefComponent>();

        // 空引用表示该槽使用默认材质，同时保证 Inspector 显示全部槽位。
        materialRefs->Materials.resize(materialSlotCount);

        for(uint32_t submeshIndex = 0; submeshIndex < submeshCount; ++submeshIndex)
        {
            const XJSubmesh* submesh = gpuMesh->GetSubmesh(submeshIndex);

            if(!submesh)
                continue;

            // MaterialSlot 来自 glTF primitive metadata。
            auto material = CreateMaterialForSlot(data.MeshRenderer.Materials, submesh->MaterialSlot, ctx); 

            if (!material)
            {
                spdlog::error("Scene instantiate failed: material slot {} could not be created.", submesh->MaterialSlot);
                return false;
            }
            
            comp.AddMesh(gpuMesh, material, submeshIndex);
        }
        
        return comp.XJGetMeshCount() == submeshCount;
    }

    void XJSceneInstantiator::ApplyCamera(const XJSceneEntityData& data, XJEntity& entity)
    {
        auto& cam = entity.AddComponent<XJCameraComponent>();
        if (data.Camera.UUID != 0)
            cam.XJSetUUID(data.Camera.UUID);

        cam.XJSetEnabled(data.Camera.Enabled);
        cam.XJSetFov(data.Camera.Fov);
        cam.XJSetNear(data.Camera.NearClip);
        cam.XJSetFar(data.Camera.FarClip);
        cam.XJSetCameraMode(data.Camera.Orbit ? CameraMode::Orbit : CameraMode::Free);
        cam.XJSetTarget(data.Camera.Target);
        cam.XJSetRadius(data.Camera.Radius);
    }

    bool XJSceneInstantiator::ApplyHierarchy(const XJSceneAsset& asset, XJSceneInstantiateContext& ctx)
    {
        if (HasHierarchyCycle(asset))
        {
            // 坏资产中的 A->B->A 会形成环。即使 XJNode 有运行时防护，
            // 实例化阶段也应直接拒绝恢复这批层级数据，避免留下半正确树结构。
            spdlog::error("Scene instantiate skipped hierarchy restore: cycle detected in scene asset.");
            return false;
        }

        for (const auto& entityData : asset.Entities)
        {
        
            if (entityData.Parent == 0)
                continue;

            if (entityData.Parent == entityData.UUID)
            {
                spdlog::warn("Scene instantiate skipped self-parent entity uuid={}", static_cast<uint64_t>(entityData.UUID));
                continue;
            }

            auto parentIt = ctx.EntityMap.find(entityData.Parent);
            auto childIt = ctx.EntityMap.find(entityData.UUID);
            if (parentIt == ctx.EntityMap.end() ||
                childIt == ctx.EntityMap.end() ||
                !parentIt->second ||
                !childIt->second)
            {
                return false;
            }

            parentIt->second->XJAddChild(childIt->second);
            
            if (childIt->second->XJGetParent() != parentIt->second)
            {
                return false;
            }
        }
        return true;
    }

    XJEntity* XJSceneInstantiator::FindInstantiatedEntity(const XJSceneInstantiateContext& ctx, XJUUID id) 
    {
        auto it = ctx.EntityMap.find(id);
        return (it != ctx.EntityMap.end()) ? it->second : nullptr;
    }

    void XJSceneInstantiator::ApplyLight(const XJSceneEntityData& data, XJEntity& entity)
    {
        auto& light = entity.AddComponent<XJLightComponent>();
        if (data.Light.UUID != 0)
            light.XJSetUUID(data.Light.UUID);

        light.XJSetEnable(data.Light.Enabled);
        light.XJSetLightType(static_cast<XJLightType>(data.Light.Type));
        light.XJSetColor(data.Light.Color);
        light.XJSetIntensity(data.Light.Intensity);
        light.XJSetRange(data.Light.Range);
        light.XJSetOuterAngleDegrees(data.Light.OuterAngleDegrees);
        light.XJSetInnerAngleDegrees(data.Light.InnerAngleDegrees);
    }

    void XJSceneInstantiator::ApplyRigidBody(const XJSceneEntityData& data, XJEntity& entity)
    {
        auto& rigidBody = entity.AddComponent<XJRigidBodyComponent>();

        if(data.RigidBody.UUID != 0)
            rigidBody.XJSetUUID(data.RigidBody.UUID);

        // 校验阶段已经拦过越界值，这里 clamp 只是防御性兜底，
        // 防止有人绕过 ValidateAsset 直接调用 Instantiate。
        rigidBody.MotionType = static_cast<XJMotionType>(
            std::clamp(data.RigidBody.MotionType, 0, 2));

        rigidBody.Mass = data.RigidBody.Mass;
        rigidBody.LinearDamping = data.RigidBody.LinearDamping;
        rigidBody.AngularDamping = data.RigidBody.AngularDamping;
        rigidBody.GravityFactor = data.RigidBody.GravityFactor;
        rigidBody.AllowSleep = data.RigidBody.AllowSleep;
        rigidBody.ContinuousCollision = data.RigidBody.ContinuousCollision;
        rigidBody.Friction = data.RigidBody.Friction;
        rigidBody.Restitution = data.RigidBody.Restitution;
        rigidBody.LockLinearX = data.RigidBody.LockLinearX;
        rigidBody.LockLinearY = data.RigidBody.LockLinearY;
        rigidBody.LockLinearZ = data.RigidBody.LockLinearZ;
        rigidBody.LockAngularX = data.RigidBody.LockAngularX;
        rigidBody.LockAngularY = data.RigidBody.LockAngularY;
        rigidBody.LockAngularZ = data.RigidBody.LockAngularZ;
        rigidBody.Enabled = data.RigidBody.Enabled;
    }

    void XJSceneInstantiator::ApplyCollider(const XJSceneEntityData& data, XJEntity& entity)
    {
        auto& collider = entity.AddComponent<XJColliderComponent>();

        if (data.Collider.UUID != 0)
            collider.XJSetUUID(data.Collider.UUID);
        collider.LayerId = data.Collider.LayerId;

        collider.Shapes.clear();
        collider.Shapes.reserve(data.Collider.Shapes.size());

        for (const auto& source : data.Collider.Shapes)
        {
            XJColliderShape shape;
            shape.ShapeId = source.ShapeId;
            shape.Type = static_cast<XJColliderShapeType>(source.Type);
            shape.LocalPosition = source.LocalPosition;
            shape.LocalEulerDegrees = source.LocalEuler;
            shape.Size = source.Size;
            shape.Radius = source.Radius;
            shape.HalfHeight = source.HalfHeight;
            shape.IsSensor = source.IsSensor;
            shape.bUseRenderMesh = source.UseRenderMesh;
            shape.MaxHullPoints = source.MaxHullPoints;

            collider.Shapes.push_back(shape);
        }
    }
}
