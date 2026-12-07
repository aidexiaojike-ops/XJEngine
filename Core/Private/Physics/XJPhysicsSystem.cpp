#include "Physics/XJPhysicsSystem.h"
#include <chrono>
#include "Render/Resource/XJMesh.h"

#include "Physics/XJPhysicsQueryService.h"
#include "Physics/XJPhysicsWorld.h"
#include "XJJoltConversions.h"

#include "ECS/Component/XJColliderComponent.h"
#include "ECS/Component/XJRigidBodyComponent.h"
#include "ECS/Component/XJTransformComponent.h"
#include "ECS/Component/Material/XJSurfaceMaterialComponent.h"
#include "ECS/Component/XJCharacterControllerComponent.h"
#include "ECS/Component/XJPhysicsJointComponent.h"
#include "ECS/XJEntity.h"
#include "ECS/XJScene.h"

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Body/BodyID.h>

#include <spdlog/spdlog.h>

#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <map>

namespace XJ
{
    namespace
    {
        // 从实体的 XJSurfaceMaterialComponent 取渲染网格顶点，
        // 填充 desc 的 MeshVertices/MeshIndices 或 HullPoints。
        //
        // 关键：绝不把渲染网格直接用于 Dynamic。
        // Jolt 的 MeshShape 没有体积和惯性，动态物体会穿透、抖动、爆炸。
        // 有动态需求时自动降级为 ConvexHull（凸包近似）。
        bool FillShapeFromRenderMesh(XJEntity& entity,
            const XJColliderShape& shape, XJPhysicsShapeDesc& outDesc,
            bool dynamicBody, std::string& outError)

        {
            if(!entity.HasComponent<XJSurfaceMaterialComponent>())
            {
                outError = "bUseRenderMesh requires a mesh renderer on the entity";
                return false;
            }

            const auto& materialComponent = entity.GetComponent<XJSurfaceMaterialComponent>();

            if(materialComponent.XJGetMaterialCount() == 0)
            {
                outError = "bUseRenderMesh requires at least one mesh";
                return false;
            }

             // 只取第一个网格。多网格实体需要多个 Collider Shape，
            // 由调用方按需拆分。
            const XJMesh* mesh = materialComponent.XJGetMesh(0);
            if (!mesh)
            {
                outError = "render mesh is null";
                return false;
            }

            const auto& positions = mesh->GetCpuPositions();
            const auto& indices = mesh->GetCpuIndices();

            if (positions.empty())
            {
                outError = "render mesh has no CPU positions";
                return false;
            }

            outDesc.MeshVertices.clear();
            outDesc.MeshVertices.reserve(positions.size());
            for (const glm::vec3& position : positions)
                outDesc.MeshVertices.push_back(glm::dvec3(position));

            if (dynamicBody)
            {
                // 动态降级成凸包。
                outDesc.Type = XJColliderShapeType::ConvexHull;
                outDesc.HullPoints = outDesc.MeshVertices;
                outDesc.MeshVertices.clear();
                outDesc.MeshIndices.clear();

                spdlog::warn(
                    "Entity {} uses bUseRenderMesh with a Dynamic body; "
                    "falling back to ConvexHull. Jolt mesh shapes cannot be dynamic.",
                    static_cast<uint32_t>(entity.GetEcsEntity()));
                return true;
            }

            if (indices.empty())
            {
                outError = "render mesh has no CPU indices";
                return false;
            }

            outDesc.Type = XJColliderShapeType::TriangleMesh;
            outDesc.MeshIndices = indices;
            return true;
        }
        // Jolt 的 BodyID 与引擎侧的 XJPhysicsBodyId 之间的唯一转换点。
        //
        // 两者携带的信息完全相同：BodyID 内部就是
        // "(序列号 << 23) | 索引"，GetIndexAndSequenceNumber() 取回整个 32 位值。
        // 序列号保证了刚体销毁后旧 ID 不会被新刚体复用，所以这个转换是无损的。
        XJPhysicsBodyId ToEngineBodyId(const JPH::BodyID& joltId)
        {
            XJPhysicsBodyId id;
            id.Value = joltId.GetIndexAndSequenceNumber();
            return id;
        }

        // 从实体的世界变换读出位置/旋转/缩放。
        // 没有 Transform 时退化为原点 + 单位旋转 + 单位缩放。
        struct XJEntityWorldPose
        {
            glm::dvec3 Position{ 0.0 };
            glm::dquat Rotation{ 1.0, 0.0, 0.0, 0.0 };
            glm::dvec3 Scale{ 1.0 };
        };

        XJEntityWorldPose ReadWorldPose(XJEntity& entity)
        {
            XJEntityWorldPose pose;
            if (!entity.HasComponent<XJTransformComponent>())
                return pose;

            const auto& transform = entity.GetComponent<XJTransformComponent>();
            transform.ReadWorldPosition(pose.Position);
            transform.ReadWorldRotation(pose.Rotation);
            transform.ReadLossyWorldScale(pose.Scale);
            return pose;
        }
        
        

        // 由实体上的两个组件组装出物理层的 Body 描述。
        // 返回 false 表示这个实体不参与物理（或配置非法）。
        // outError 只在"应该报错"的情况下填写。
        bool BuildBodyDesc(XJEntity& entity, XJPhysicsBodyDesc& outDesc,
            bool& outShouldWarnMissingCollider, std::string& outError)
        {
            // 角色和刚体互斥。
            if (entity.HasComponent<XJCharacterControllerComponent>())
                return false;

            outShouldWarnMissingCollider = false;

            const bool hasCollider = entity.HasComponent<XJColliderComponent>();
            const bool hasRigidBody = entity.HasComponent<XJRigidBodyComponent>();

            // 只有 RigidBody 没有 Collider -> 不创建，交给调用方警告一次
            if (hasRigidBody && !hasCollider)
            {
                outShouldWarnMissingCollider = true;
                return false;
            }

            // 没有 Collider 就没有形状，不参与物理
            if (!hasCollider)
                return false;

            const XJColliderComponent& collider = entity.GetComponent<XJColliderComponent>();

            if (collider.Shapes.empty())
            {
                outError = "collider has no shapes";
                return false;
            }

            // 决策 2：所有子形状的 sensor 标志必须一致
            if (!collider.HasConsistentSensorFlag())
            {
                outError = "collider mixes sensor and non-sensor shapes";
                return false;
            }

            // 默认按 Static 处理（决策 5：只有 Collider 时自动 Static）
            XJMotionType motionType = XJMotionType::Static;

            if (hasRigidBody)
            {
                const XJRigidBodyComponent& rigidBody =
                    entity.GetComponent<XJRigidBodyComponent>();

                // 决策 4：Enabled=false 不创建 Body
                if (!rigidBody.Enabled)
                    return false;

                motionType = rigidBody.MotionType;

                outDesc.Mass = double(rigidBody.Mass);
                outDesc.Friction = rigidBody.Friction;
                outDesc.Restitution = rigidBody.Restitution;
                outDesc.LinearDamping = rigidBody.LinearDamping;
                outDesc.AngularDamping = rigidBody.AngularDamping;
                outDesc.GravityFactor = rigidBody.GravityFactor;
                outDesc.AllowSleep = rigidBody.AllowSleep;
                outDesc.ContinuousCollision = rigidBody.ContinuousCollision;
                outDesc.LockLinearX = rigidBody.LockLinearX;
                outDesc.LockLinearY = rigidBody.LockLinearY;
                outDesc.LockLinearZ = rigidBody.LockLinearZ;
                outDesc.LockAngularX = rigidBody.LockAngularX;
                outDesc.LockAngularY = rigidBody.LockAngularY;
                outDesc.LockAngularZ = rigidBody.LockAngularZ;
            }

            outDesc.MotionType = motionType;
            outDesc.LayerId = collider.LayerId;
            outDesc.IsSensor = collider.IsSensor();

            // 世界姿态：用世界坐标建 Body，父子层级在写回时再处理
            const XJEntityWorldPose pose = ReadWorldPose(entity);
            outDesc.Position = pose.Position;
            outDesc.Rotation = pose.Rotation;
            outDesc.Scale = pose.Scale;

            // 形状
            outDesc.Shapes.reserve(collider.Shapes.size());
            for (const XJColliderShape& shape : collider.Shapes)
            {
                XJPhysicsShapeDesc desc;
                desc.Type = shape.Type;
                desc.LocalPosition = glm::dvec3(shape.LocalPosition);

                // 欧拉角 -> 四元数。用 Transform 组件已有的静态工具，
                // 保证和引擎其他地方的旋转约定完全一致。
                desc.LocalRotation = XJTransformComponent::RotationFromEulerXYZ(glm::dvec3(shape.LocalEulerDegrees));

                desc.HalfExtent = glm::dvec3(shape.Size);
                desc.Radius = double(shape.Radius);
                desc.HalfHeight = double(shape.HalfHeight);
                // ---- 从渲染网格取顶点 ----
                if(shape.bUseRenderMesh)
                {
                    // TriangleMesh / ConvexHull 都从这里取顶点。
                    // 只有 Collider 没有 RigidBody 时是 Static -> Mesh；
                    // 有 Dynamic 时必须降级成 ConvexHull（Jolt 的 Mesh 不支持动态）。
                    if (!FillShapeFromRenderMesh(entity, shape, desc, motionType == XJMotionType::Dynamic, outError))
                    {
                        return false;
                    }
                }

                outDesc.Shapes.push_back(desc);
            }

            return true;
        }
    }
    class XJPhysicsSystem::Impl
    {
        public:
            Impl(XJScene& scene, XJPhysicsWorldConfig config)
                : Scene(scene),
                  SceneLifetime(scene.GetLifetimeToken()),
                  Config(config)
            {
            }

            ~Impl() { Destroy(); }

            void Create();
            void FixedUpdate(float fixedDeltaTime);
            void Destroy();

            void MarkDirty(entt::entity entity);
            bool QueueTeleport(entt::entity entity,
                const glm::dvec3& position, const glm::dquat& rotation);
            XJPhysicsSystem::Statistics BuildStatistics() const;
            void CollectDebugLines(const glm::dvec3& eye, XJPhysicsDebugFrame& frame) { World.CollectDebugLines(eye, frame); }

            // 对外（XJPhysicsSystem 转发层）读取内部状态。
            XJPhysicsQueryService* GetQuery() const { return Query.get(); }
            const std::vector<XJPhysicsContactEvent>& GetContactEvents() const
            {
                return ContactEvents;
            }
            void SetContactSink(std::function<void(const std::vector<XJPhysicsContactEvent>&)> sink)
            {
                ContactSink = std::move(sink);
            }

             // 子形状对 -> 当前活动接触。Key 用四元组打包。
            struct SubShapePairKey
            {
                uint32_t BodyA = 0;
                uint32_t BodyB = 0;
                uint32_t SubA = 0;
                uint32_t SubB = 0;

                bool operator==(const SubShapePairKey& other) const
                {
                    return BodyA == other.BodyA && BodyB == other.BodyB &&
                        SubA == other.SubA && SubB == other.SubB;
                }
            };

            struct SubShapePairKeyHash
            {
                size_t operator()(const SubShapePairKey &key)const
                {
                    // 简单混合即可，key 规模很小（几十~几百）。
                    size_t hash = key.BodyA;
                    hash = hash * 31u ^ key.BodyB;
                    hash = hash * 31u ^ key.SubA;
                    hash = hash * 31u ^ key.SubB;
                    return hash;
                }
            };

            struct ActiveContact
            {
                XJUUID EntityA{ 0 };
                XJUUID EntityB{ 0 };
                glm::dvec3 Point{ 0.0 };
                glm::dvec3 Normal{ 0.0 };
                bool Sensor = false;
            };

            // 命令入队。真正的执行在 FixedUpdate 的开头。
            bool QueueCommand(const XJPhysicsCommand& command)
            {
                if (command.Entity == XJUUID(0))
                    return false;

                if (command.Type != XJPhysicsCommandType::Teleport &&
                    (!std::isfinite(command.Vector.x) ||
                     !std::isfinite(command.Vector.y) ||
                     !std::isfinite(command.Vector.z)))
                {
                    return false;
                }

                PendingCommands.push_back(command);
                return true;
            }

            std::vector<XJPhysicsCommand> PendingCommands;

            std::unordered_map<SubShapePairKey, ActiveContact, SubShapePairKeyHash>
                ActiveContacts;

            void UpdateCharacters(float fixedDeltaTime)
            {
                if (!HasValidScene() || !WorldReady)
                    return;

                // 结构同步：新增/删除角色实体。
                const entt::registry& registry = Scene.XJGetEcsRegistry();
                auto view = registry.view<XJCharacterControllerComponent>();

                std::unordered_set<entt::entity> alive;

                for (entt::entity ecsEntity : view)
                {
                    if (Scene.IsPendingDestroy(ecsEntity))
                        continue;

                    XJEntity* entity = Scene.GetEntity(ecsEntity);
                    if (!entity || !entity->IsValid())
                        continue;

                    const auto& component =
                        entity->GetComponent<XJCharacterControllerComponent>();

                    if (!component.Enabled)
                        continue;

                    alive.insert(ecsEntity);

                    if (!EntityToCharacter.contains(ecsEntity))
                    {
                        glm::dvec3 position{ 0.0 };
                        if (entity->HasComponent<XJTransformComponent>())
                        {
                            entity->GetComponent<XJTransformComponent>()
                                .ReadWorldPosition(position);
                        }

                        XJPhysicsWorld::XJCharacterId id = 0;
                        if (World.CreateCharacter(position,
                                component.Radius, component.HalfHeight,
                                component.MaxSlopeAngleDegrees,
                                component.StepHeight,
                                component.SnapToGroundDistance, id) ==
                            XJPhysicsResult::Success)
                        {
                            EntityToCharacter.emplace(ecsEntity, id);
                        }
                    }

                    const auto it = EntityToCharacter.find(ecsEntity);
                    if (it == EntityToCharacter.end())
                        continue;

                    const glm::dvec3 desired{
                        component.DesiredVelocityX,
                        component.DesiredVelocityY,
                        component.DesiredVelocityZ };

                    World.UpdateCharacter(it->second, desired,
                        component.GravityFactor, double(fixedDeltaTime));

                    // 写回位姿。
                    glm::dvec3 position{ 0.0 };
                    glm::dquat rotation{ 1.0, 0.0, 0.0, 0.0 };
                    if (!World.GetCharacterPose(it->second, position, rotation))
                        continue;

                    if (!entity->HasComponent<XJTransformComponent>())
                        continue;

                    entity->GetComponent<XJTransformComponent>()
                        .TrySetWorldPose(position, rotation);
                }

                // 清理消失的角色。
                std::vector<entt::entity> orphans;
                for (const auto& pair : EntityToCharacter)
                {
                    if (!alive.contains(pair.first))
                        orphans.push_back(pair.first);
                }

                for (entt::entity ecsEntity : orphans)
                {
                    const auto it = EntityToCharacter.find(ecsEntity);
                    if (it != EntityToCharacter.end())
                    {
                        World.DestroyCharacter(it->second);
                        EntityToCharacter.erase(it);
                    }
                }
            }
    
            struct JointBinding 
            {
                XJPhysicsWorld::XJJointId Id;
                entt::entity Other;
                XJUUID ComponentId;
            };

            std::unordered_map<entt::entity, JointBinding> EntityToJoint;
            std::unordered_set<entt::entity> WarnedJoint;           

            void SyncJoints() 
            {
                if (!HasValidScene() || !WorldReady) 
                    return;

                const auto joints = Scene.XJGetEcsRegistry().view<XJPhysicsJointComponent>();
                std::unordered_set<entt::entity> alive;

                for (auto id : joints) 
                {
                    auto* a = Scene.GetEntity(id);
                    if (!a || Scene.IsPendingDestroy(id) || !a->IsActiveInHierarchy()) 
                        continue;

                    const auto& joint = a->GetComponent<XJPhysicsJointComponent>();
                    const auto& s = joint.Settings;
                    if (!s.Enabled || s.OtherEntity == 0) 
                        continue;
                    
                    const auto warn = [&](const char* reason) 
                    {
                        if (WarnedJoint.insert(id).second)
                            spdlog::warn("Joint A={} B={}: {}", static_cast<uint64_t>(a->XJGetUUID()),
                                         static_cast<uint64_t>(s.OtherEntity), reason);
                    };

                    auto* b = Scene.FindEntityByUUID(s.OtherEntity);

                    if (!b || b == a) 
                    { 
                        warn("missing or self-referencing target"); continue; 
                    }
                    if (Scene.IsPendingDestroy(b->GetEcsEntity()) || !b->IsActiveInHierarchy()) 
                        continue;

                    auto bodyA = EntityToBody.find(id), bodyB = EntityToBody.find(b->GetEcsEntity());

                    if (bodyA == EntityToBody.end() || bodyB == EntityToBody.end()) 
                        continue;

                    if (auto binding = EntityToJoint.find(id); binding != EntityToJoint.end())
                    {
                        if (binding->second.Other == b->GetEcsEntity() && binding->second.ComponentId == joint.XJGetUUID())
                        {
                            alive.insert(id);
                            continue;
                        }
                        World.DestroyJoint(binding->second.Id);
                        EntityToJoint.erase(binding);
                    }

                    if (const char* why = s.Error()) 
                    { 
                        warn(why); continue; 
                    }

                    if (!a->HasComponent<XJTransformComponent>() || !b->HasComponent<XJTransformComponent>()) 
                    {
                        warn("both bodies need Transform"); continue;
                    }
                    XJTransformWorldState wa, wb;

                    if (a->GetComponent<XJTransformComponent>().EvaluateWorld(wa) != XJTransformStatus::Success ||
                        b->GetComponent<XJTransformComponent>().EvaluateWorld(wb) != XJTransformStatus::Success) 
                    {
                        warn("cannot evaluate joint frames"); continue;
                    }
                    // 注意是两个不同矩阵；w=1 表示位置。
                    glm::dvec3 pA{wa.Matrix * glm::dvec4(s.LocalAnchorA, 1.0)};
                    glm::dvec3 pB{wb.Matrix * glm::dvec4(s.LocalAnchorB, 1.0)};
                    glm::dvec3 axis{0,1,0}, normal{1,0,0};

                    if (s.Type == XJPhysicsJointType::Hinge) 
                    {
                        axis = glm::normalize(wa.Rotation * glm::dvec3{s.LocalAxisA});
                        glm::dvec3 ref = wa.Rotation * glm::dvec3{s.LocalNormalA};
                        // 参考方向投影到垂直于轴的平面。只标准化临时值，不回写用户配置。
                        normal = glm::normalize(ref - axis * glm::dot(axis, ref));
                    }
                    XJPhysicsWorld::XJJointId jointId = 0;
                    if (World.CreateJoint(s.Type, bodyA->second.GetIndexAndSequenceNumber(),
                            bodyB->second.GetIndexAndSequenceNumber(), pA, pB, axis, normal,
                            s.LimitMinRadians, s.LimitMaxRadians, s.MinDistance, s.MaxDistance,
                            jointId) == XJPhysicsResult::Success) 
                    {
                        EntityToJoint.emplace(id, JointBinding{jointId, b->GetEcsEntity(), joint.XJGetUUID()});
                        alive.insert(id);
                        WarnedJoint.erase(id);
                    }
                }
                for (auto it = EntityToJoint.begin(); it != EntityToJoint.end();) 
                {
                    if (alive.contains(it->first)) 
                    { 
                        ++it; continue; 
                    }

                    World.DestroyJoint(it->second.Id);
                    it = EntityToJoint.erase(it);
                }
            }

            // 原始 BodyID -> 实体 UUID。
            // 同时过滤：不存在、已排队销毁、正在销毁。
            bool ResolveBodyEntity(uint32_t bodyIdValue, XJUUID& outEntity) const
            {
                const JPH::BodyID joltId(bodyIdValue);
                if (joltId.IsInvalid())
                    return false;

                const auto it = BodyToEntity.find(joltId);
                if (it == BodyToEntity.end())
                    return false;

                const entt::entity ecsEntity = it->second;

                // 待销毁实体不参与事件派发：
                // 脚本可能在上一帧已经请求删除，但 registry 里还活着。
                if (Scene.IsPendingDestroy(ecsEntity))
                    return false;

                XJEntity* entity = Scene.GetEntity(ecsEntity);
                if (!entity || !entity->IsValid())
                    return false;

                outEntity = entity->XJGetUUID();
                return outEntity != XJUUID(0);
            }

            // 处理上一步的原始接触，产出本步的 Enter/Stay/Exit 列表。
            void ProcessContacts()
            {
                ContactEvents.clear();

                if (!RawContacts.empty())
                {
                    for (const XJPhysicsRawContact& raw : RawContacts)
                    {
                        ProcessSingleContact(raw);
                    }
                    RawContacts.clear();
                }

                // 从活动集合重建"实体对 -> 接触数"，与上一步对比得出相位。
                std::map<std::pair<uint64_t, uint64_t>, ActiveContact> representative;

                for (const auto& pair : ActiveContacts)
                {
                    const ActiveContact& contact = pair.second;

                    const uint64_t a = static_cast<uint64_t>(contact.EntityA);
                    const uint64_t b = static_cast<uint64_t>(contact.EntityB);
                    const std::pair<uint64_t, uint64_t> key{ std::min(a, b), std::max(a, b) };

                    representative.emplace(key, contact);
                }

                const auto alive = [this](XJUUID id) {
                    auto* entity = Scene.FindEntityByUUID(id);
                    return entity && entity->IsValid() && !Scene.IsPendingDestroy(entity->GetEcsEntity());
                };
                for (const auto& pair : representative)
                {
                    if (!alive(pair.second.EntityA) || !alive(pair.second.EntityB))
                        continue;

                    XJPhysicsContactEvent event;
                    event.EntityA = XJUUID(pair.first.first);
                    event.EntityB = XJUUID(pair.first.second);

                    event.Point = pair.second.Point;
                    event.Normal = pair.second.Normal;
                    event.Sensor = pair.second.Sensor;

                    if (!PreviousPairs.contains(pair.first))
                        event.Phase = XJPhysicsContactPhase::Enter;
                    else
                        event.Phase = XJPhysicsContactPhase::Stay;

                    ContactEvents.push_back(event);
                }

                // 上一步有、这一步没有 -> Exit
                for (const auto& pair : PreviousPairs)
                {
                    if (representative.contains(pair.first) || !alive(pair.second.EntityA) || !alive(pair.second.EntityB))
                        continue;

                    XJPhysicsContactEvent event;
                    event.Phase = XJPhysicsContactPhase::Exit;
                    event.Sensor = pair.second.Sensor;
                    event.EntityA = XJUUID(pair.first.first);
                    event.EntityB = XJUUID(pair.first.second);
                    // Exit 没有有效接触点，几何字段保持 0；
                    // 需要点/法线的逻辑应该读 Enter/Stay 的那一次。
                    ContactEvents.push_back(event);
                }

                // 稳定排序，测试和脚本都依赖确定性顺序。
                std::sort(ContactEvents.begin(), ContactEvents.end(),
                    [](const XJPhysicsContactEvent& lhs, const XJPhysicsContactEvent& rhs)
                    {
                        const uint64_t la = static_cast<uint64_t>(lhs.EntityA);
                        const uint64_t lb = static_cast<uint64_t>(lhs.EntityB);
                        const uint64_t ra = static_cast<uint64_t>(rhs.EntityA);
                        const uint64_t rb = static_cast<uint64_t>(rhs.EntityB);
                        if (la != ra) return la < ra;
                        if (lb != rb) return lb < rb;
                        return static_cast<int>(lhs.Phase) < static_cast<int>(rhs.Phase);
                    });

                PreviousPairs = std::move(representative);
            }

            void ProcessSingleContact(const XJPhysicsRawContact& raw)
            {
                XJUUID entityA{ 0 };
                XJUUID entityB{ 0 };

                // Removal can arrive after the entity mapping is gone.
                SubShapePairKey key{ raw.BodyA, raw.BodyB, raw.SubA, raw.SubB };
                if (key.BodyA > key.BodyB)
                {
                    std::swap(key.BodyA, key.BodyB);
                    std::swap(key.SubA, key.SubB);
                }

                if (raw.Op == XJPhysicsRawContactOp::Removed)
                {
                    ActiveContacts.erase(key);
                    return;
                }

                if (!ResolveBodyEntity(raw.BodyA, entityA) || !ResolveBodyEntity(raw.BodyB, entityB))
                    return;
                const bool swapped = entityA > entityB;
                if (swapped)
                    std::swap(entityA, entityB);
                ActiveContact contact;
                contact.EntityA = entityA;
                contact.EntityB = entityB;
                contact.Point = raw.Point;
                contact.Normal = swapped ? -raw.Normal : raw.Normal;
                contact.Sensor = raw.Sensor;

                ActiveContacts[key] = contact;
            }

          
        private:
            bool HasValidScene() const
            {
                return !SceneLifetime.expired();
            }

            // 结构同步：在 StructureRevision 变化时做全表 diff
            void SyncStructure();

            // 尝试为实体创建 Body。失败时记录日志并返回 false。
            bool TryCreateBody(XJEntity& entity);

            // 销毁某个实体的 Body（如果存在），并从双向表移除
            void DestroyBodyOf(entt::entity entity);

            // 销毁所有 Body（OnDestroy 和结构重建时用）
            void DestroyAllBodies();

            // BeforeEntityDestroy 回调
            void OnBeforeEntityDestroy(XJEntity& entity) noexcept;

            // 写回 Dynamic Body 的位置与旋转到 ECS Transform
            void WriteBackTransforms();

            // 检测 Dynamic 实体的缩放变化（只警告，不重建 Shape）
            void DetectScaleChanges();

            XJScene& Scene;
            std::weak_ptr<void> SceneLifetime;
            XJPhysicsWorldConfig Config;

            XJPhysicsWorld World;
            bool WorldReady = false;

            // ---- BodyID 双向映射（只在这个 Impl 内）----
            std::unordered_map<entt::entity, JPH::BodyID> EntityToBody;
            std::unordered_map<JPH::BodyID, entt::entity> BodyToEntity;

            // 创建时记录的世界缩放，用于检测运行期缩放变化
            std::unordered_map<entt::entity, glm::dvec3> EntityCreatedScale;

            // ---- 三层同步状态 ----
            entt::connection DestroyConnection;
            uint64_t LastStructureRevision = 0;
            std::unordered_set<entt::entity> PendingDestroy;
            std::unordered_set<entt::entity> DirtyEntities;

            // ---- 命令队列 ----
            // （命令结构 XJPhysicsCommand 定义在 XJPhysicsTypes.h，
            //   和脚本服务共用同一套类型。）

            // ---- 查询门面 ----
            std::unique_ptr<XJPhysicsQueryService> Query;

            // ---- 接触事件出口 ----
            std::function<void(const std::vector<XJPhysicsContactEvent>&)> ContactSink;

            // ---- 一次性警告去重 ----
            std::unordered_set<entt::entity> WarnedWriteBackFailure;
            std::unordered_set<entt::entity> WarnedScaleChange;
            std::unordered_set<entt::entity> WarnedMissingCollider;

              // 上一步每个"实体对"的有效接触数量，用来判定 Enter/Stay/Exit。
            std::map<std::pair<uint64_t, uint64_t>, ActiveContact> PreviousPairs;

            std::vector<XJPhysicsRawContact> RawContacts;
            std::vector<XJPhysicsContactEvent> ContactEvents;   // 本步待派发

            // 实体 -> 角色 id。没有角色的实体不在表里。
            std::unordered_map<entt::entity, XJPhysicsWorld::XJCharacterId> EntityToCharacter;

            uint64_t TotalSteps = 0;
            double LastStepMs = 0, PeakStepMs = 0;
            uint64_t FailedWriteBacks = 0;
    };
    
    void XJPhysicsSystem::Impl::Create()
    {
        if (!HasValidScene())
        {
            spdlog::error("XJPhysicsSystem::Create failed: scene is no longer alive.");
            return;
        }

        if (World.Initialize(Config) != XJPhysicsResult::Success)
        {
            spdlog::error("XJPhysicsSystem::Create failed: physics world initialization failed.");
            return;
        }
        WorldReady = true;

        // 连接实体销毁通知。照抄 XJScriptSystem 的用法。
        DestroyConnection = Scene.BeforeEntityDestroy()
            .connect<&Impl::OnBeforeEntityDestroy>(*this);

        // 记录当前结构版本，并做一次全量扫描
        LastStructureRevision = Scene.GetStructureRevision();
        SyncStructure();

        // 查询门面：把 World 的原始 BodyID 解析成实体 UUID。
        Query = std::make_unique<XJPhysicsQueryService>(World,
            [this](uint32_t bodyIdValue, XJUUID& outEntity)
            {
                return ResolveBodyEntity(bodyIdValue, outEntity);
            });

        spdlog::info("XJPhysicsSystem created: bodies={}", EntityToBody.size());
    }

    void XJPhysicsSystem::Impl::Destroy()
    {
        // 释放顺序：先断开通知，再销毁 Body，最后销毁 World。
        if (DestroyConnection)
            DestroyConnection.release();

        if (WorldReady)
        {
            DestroyAllBodies();
            World.Shutdown();
            WorldReady = false;
        }

        PendingDestroy.clear();
        DirtyEntities.clear();
        PendingCommands.clear();
        ActiveContacts.clear();
        PreviousPairs.clear();
        RawContacts.clear();
        ContactEvents.clear();
        Query.reset();
        ContactSink = nullptr;
        WarnedWriteBackFailure.clear();
        WarnedScaleChange.clear();
        WarnedMissingCollider.clear();
        LastStructureRevision = 0;
        TotalSteps = 0;
        LastStepMs = PeakStepMs = 0;
        FailedWriteBacks = 0;
        EntityToJoint.clear();
    }

    void XJPhysicsSystem::Impl::OnBeforeEntityDestroy(XJEntity& entity) noexcept
    {
        // 只入队，不做任何实际删除。
        // 真正的 DestroyBody 在下一个 FixedUpdate 开头执行，
        // 因为回调发生时物理世界可能正在被遍历。
        PendingDestroy.insert(entity.GetEcsEntity());
    }

    void XJPhysicsSystem::Impl::SyncStructure()
    {
        if (!HasValidScene() || !WorldReady)
            return;

        const entt::registry& registry = Scene.XJGetEcsRegistry();

        // ---- 1. 找出所有应该存在 Body 的实体 ----
        std::unordered_set<entt::entity> alive;
        auto view = registry.view<XJColliderComponent>();
        for (entt::entity ecsEntity : view)
        {
            // 已排队销毁的实体不再参与物理，即使它还在 registry 里
            if (Scene.IsPendingDestroy(ecsEntity))
                continue;

            XJEntity* entity = Scene.GetEntity(ecsEntity);
            if (!entity || !entity->IsValid())
                continue;

            alive.insert(ecsEntity);

            if (!EntityToBody.contains(ecsEntity))
                TryCreateBody(*entity);
        }

        // ---- 2. 找出需要销毁的 ----
        std::vector<entt::entity> orphans;
        orphans.reserve(EntityToBody.size());
        for (const auto& pair : EntityToBody)
        {
            if (!alive.contains(pair.first))
                orphans.push_back(pair.first);
        }

        for (entt::entity ecsEntity : orphans)
            DestroyBodyOf(ecsEntity);
    }
    bool XJPhysicsSystem::Impl::TryCreateBody(XJEntity& entity)
    {
        XJPhysicsBodyDesc desc;
        bool shouldWarnMissingCollider = false;
        std::string error;

        if (!BuildBodyDesc(entity, desc, shouldWarnMissingCollider, error))
        {
            if (shouldWarnMissingCollider)
            {
                const entt::entity ecsEntity = entity.GetEcsEntity();
                if (WarnedMissingCollider.insert(ecsEntity).second)
                {
                    spdlog::warn(
                        "Entity has XJRigidBodyComponent but no XJColliderComponent; "
                        "no physics body will be created. entity={}",
                        static_cast<uint32_t>(ecsEntity));
                }
            }
            else if (!error.empty())
            {
                spdlog::error("Physics body creation rejected for entity {}: {}",
                    static_cast<uint32_t>(entity.GetEcsEntity()), error);
            }
            return false;
        }

        XJPhysicsBodyId bodyId;
        if (World.CreateBody(desc, bodyId) != XJPhysicsResult::Success)
        {
            // World 内部已经记录了具体原因
            return false;
        }

        const JPH::BodyID joltId(bodyId.Value);
        const entt::entity ecsEntity = entity.GetEcsEntity();

        EntityToBody.emplace(ecsEntity, joltId);
        BodyToEntity.emplace(joltId, ecsEntity);
        EntityCreatedScale.emplace(ecsEntity, desc.Scale);

        // 新创建的实体允许重新警告
        WarnedWriteBackFailure.erase(ecsEntity);
        WarnedScaleChange.erase(ecsEntity);
        WarnedMissingCollider.erase(ecsEntity);

        return true;
    }

    void XJPhysicsSystem::Impl::DestroyBodyOf(entt::entity ecsEntity)
    {
        for (auto joint = EntityToJoint.begin(); joint != EntityToJoint.end();)
        {
            if (joint->first == ecsEntity || joint->second.Other == ecsEntity)
            {
                World.DestroyJoint(joint->second.Id);
                joint = EntityToJoint.erase(joint);
            }
            else
            {
                ++joint;
            }
        }

        const auto it = EntityToBody.find(ecsEntity);
        if (it != EntityToBody.end())
        {
            const JPH::BodyID joltId = it->second;

            World.DestroyBody(ToEngineBodyId(joltId));

            BodyToEntity.erase(joltId);
            EntityToBody.erase(it);
        }

        EntityCreatedScale.erase(ecsEntity);
        WarnedWriteBackFailure.erase(ecsEntity);
        WarnedScaleChange.erase(ecsEntity);
        WarnedMissingCollider.erase(ecsEntity);
        WarnedJoint.erase(ecsEntity);
    }

    void XJPhysicsSystem::Impl::DestroyAllBodies()
    {
        // 先收集再销毁，避免在遍历 map 时修改它
        std::vector<entt::entity> entities;
        entities.reserve(EntityToBody.size());
        for (const auto& pair : EntityToBody)
            entities.push_back(pair.first);

        for (const auto& joint : EntityToJoint)
            World.DestroyJoint(joint.second.Id);
        EntityToJoint.clear();

        for (entt::entity ecsEntity : entities)
            DestroyBodyOf(ecsEntity);

        EntityToBody.clear();
        BodyToEntity.clear();
        EntityCreatedScale.clear();
    }
    
    void XJPhysicsSystem::Impl::FixedUpdate(float fixedDeltaTime)
    {
        const auto start = std::chrono::steady_clock::now();
        if (!HasValidScene() || !WorldReady)
            return;

        // ---- 1. 处理待销毁 ----
        if (!PendingDestroy.empty())
        {
            std::vector<entt::entity> toDestroy(PendingDestroy.begin(), PendingDestroy.end());
            PendingDestroy.clear();
            for (entt::entity ecsEntity : toDestroy)
                DestroyBodyOf(ecsEntity);
        }

        // ---- 2. 结构同步（只在结构版本变化时真正执行）----
        const uint64_t revision = Scene.GetStructureRevision();
        if (revision != LastStructureRevision)
        {
            LastStructureRevision = revision;
            SyncStructure();
        }

        // ---- 3. 处理脏标记重建 ----
        if (!DirtyEntities.empty())
        {
            std::vector<entt::entity> dirty(DirtyEntities.begin(), DirtyEntities.end());
            DirtyEntities.clear();

            for (entt::entity ecsEntity : dirty)
            {
                DestroyBodyOf(ecsEntity);

                XJEntity* entity = Scene.GetEntity(ecsEntity);
                if (entity && entity->IsValid() && !Scene.IsPendingDestroy(ecsEntity))
                    TryCreateBody(*entity);
            }
        }

        // ---- 关节同步 ----
        SyncJoints();

        // ---- 4. 执行命令队列（FIFO，保证同一脚本的提交顺序不乱）----
        if (!PendingCommands.empty())
        {
            std::vector<XJPhysicsCommand> commands = std::move(PendingCommands);
            PendingCommands.clear();

            for (const XJPhysicsCommand& command : commands)
            {
                // 每个命令执行前重新解析目标：
                // 队列里排在前面的命令可能已经销毁了实体。
                XJEntity* target = Scene.FindEntityByUUID(command.Entity);
                if (!target || !target->IsValid())
                {
                    spdlog::warn("Physics command ignored: entity {} no longer exists.",
                        static_cast<uint64_t>(command.Entity));
                    continue;
                }

                const auto it = EntityToBody.find(target->GetEcsEntity());
                if (it == EntityToBody.end())
                {
                    spdlog::warn("Physics command ignored: entity {} has no body.",
                        static_cast<uint64_t>(command.Entity));
                    continue;
                }

                const XJPhysicsBodyId handle = ToEngineBodyId(it->second);

                switch (command.Type)
                {
                    case XJPhysicsCommandType::Teleport:
                        World.SetBodyPose(handle, command.Position, command.Rotation, true);
                        break;

                    case XJPhysicsCommandType::AddForce:
                        World.AddForce(handle, command.Vector);
                        break;

                    case XJPhysicsCommandType::AddImpulse:
                        World.AddImpulse(handle, command.Vector);
                        break;

                    case XJPhysicsCommandType::SetLinearVelocity:
                        World.SetLinearVelocity(handle, command.Vector);
                        break;
                }
            }
        }

        // ---- 5. 步进 ----
        const XJPhysicsResult stepResult = World.Step(double(fixedDeltaTime));
        if (stepResult != XJPhysicsResult::Success)
        {
            spdlog::error("Physics step failed, result={}",
                XJPhysicsResultToString(stepResult));
            return;
        }
        ++TotalSteps;

        // ---- 6. 写回 Dynamic 的位姿 ----
        WriteBackTransforms();
        // ---- 角色同步：提交期望速度并写回位姿 ----
        UpdateCharacters(fixedDeltaTime);

        // 取出本步收集的原始接触，然后产出 Enter/Stay/Exit。
        // 必须在 Step 之后、且在任何实体销毁之前处理，
        // 这样 ResolveBodyEntity 看到的是本步有效的映射。
        World.TakeRawContacts(RawContacts);
        ProcessContacts();

        // ---- 7. 缩放变化检测（只警告，不重建形状）----
        DetectScaleChanges();

        // ---- 8. 把本步接触事件交给外部（脚本收件箱等）----
        if (ContactSink)
            ContactSink(ContactEvents);
        LastStepMs = std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        PeakStepMs = std::max(PeakStepMs, LastStepMs);
    }

    void XJPhysicsSystem::Impl::WriteBackTransforms()
    {
        if (!HasValidScene())
            return;

        for (const auto& pair : EntityToBody)
        {
            const entt::entity ecsEntity = pair.first;

            // 已排队销毁的实体不写回，避免把即将消失的实体的 Transform 改动
            if (Scene.IsPendingDestroy(ecsEntity))
                continue;

            XJEntity* entity = Scene.GetEntity(ecsEntity);
            if (!entity || !entity->IsValid())
                continue;

            // 只有 Dynamic 由物理系统拥有位置和旋转写入权。
            // Kinematic 由游戏逻辑驱动，Static 根本不该动。
            if (entity->HasComponent<XJRigidBodyComponent>())
            {
                const XJRigidBodyComponent& rigidBody =
                    entity->GetComponent<XJRigidBodyComponent>();
                if (rigidBody.MotionType != XJMotionType::Dynamic)
                    continue;
            }
            else
            {
                // 只有 Collider 的是隐式 Static，不写回
                continue;
            }

            if (!entity->HasComponent<XJTransformComponent>())
                continue;

            glm::dvec3 position{ 0.0 };
            glm::dquat rotation{ 1.0, 0.0, 0.0, 0.0 };
            if (!World.GetBodyPose(ToEngineBodyId(pair.second), position, rotation))
                continue;

            XJTransformComponent& transform =
                entity->GetComponent<XJTransformComponent>();

            const XJTransformStatus status = transform.TrySetWorldPose(position, rotation);
            if (status == XJTransformStatus::Success)
                continue;

            ++FailedWriteBacks;

            // 首次失败才警告，避免每帧刷屏
            if (WarnedWriteBackFailure.insert(ecsEntity).second)
            {
                spdlog::warn(
                    "Physics write-back failed for entity {} (status={}). "
                    "The parent hierarchy likely cannot represent the body pose. "
                    "This entity will be skipped until it is recreated.",
                    static_cast<uint32_t>(ecsEntity), static_cast<int>(status));
            }
        }
    }
    void XJPhysicsSystem::Impl::DetectScaleChanges()
    {
        if (!HasValidScene())
            return;

        for (const auto& pair : EntityToBody)
        {
            const auto scaleIt = EntityCreatedScale.find(pair.first);
            if (scaleIt == EntityCreatedScale.end())
                continue;

            XJEntity* entity = Scene.GetEntity(pair.first);
            if (!entity || !entity->IsValid())
                continue;
            if (!entity->HasComponent<XJTransformComponent>())
                continue;

            glm::dvec3 currentScale{ 1.0 };
            entity->GetComponent<XJTransformComponent>()
                .ReadLossyWorldScale(currentScale);

            const glm::dvec3 delta = currentScale - scaleIt->second;
            constexpr double kEpsilon = 1.0e-4;
            if (std::abs(delta.x) < kEpsilon && std::abs(delta.y) < kEpsilon &&
                std::abs(delta.z) < kEpsilon)
                continue;

            // 缩放不重建形状：重建会导致接触状态丢失、刚体突然弹开，
            // 而且开销很大。阶段 2 明确不支持运行期改缩放。
            if (WarnedScaleChange.insert(pair.first).second)
            {
                spdlog::warn(
                    "Entity {} changed world scale after body creation. "
                    "Physics shape keeps its original size. "
                    "Recreate the body (MarkPhysicsDirty) if this is intended.",
                    static_cast<uint32_t>(pair.first));
            }
        }
    }
    void XJPhysicsSystem::Impl::MarkDirty(entt::entity entity)
    {
        if (entity == entt::null)
            return;
        DirtyEntities.insert(entity);
    }

    bool XJPhysicsSystem::Impl::QueueTeleport(entt::entity entity,
        const glm::dvec3& position, const glm::dquat& rotation)
    {
        if (entity == entt::null || !std::isfinite(position.x) ||
            !std::isfinite(position.y) || !std::isfinite(position.z))
            return false;

        XJEntity* target = Scene.GetEntity(entity);
        if (!target || !target->IsValid())
            return false;

        XJPhysicsCommand command;
        command.Type = XJPhysicsCommandType::Teleport;
        command.Entity = target->XJGetUUID();
        command.Position = position;
        command.Rotation = rotation;

        return QueueCommand(command);
    }

    XJPhysicsSystem::Statistics XJPhysicsSystem::Impl::BuildStatistics() const
    {
        XJPhysicsSystem::Statistics stats;
        stats.BodyCount = static_cast<uint32_t>(EntityToBody.size());
        stats.PendingTeleports = static_cast<uint32_t>(PendingCommands.size());
        stats.DirtyEntities = static_cast<uint32_t>(DirtyEntities.size());
        stats.TotalSteps = TotalSteps;
        stats.ActiveBodies = World.GetActiveBodyCount();
        stats.Characters = static_cast<uint32_t>(EntityToCharacter.size());
        stats.LastStepMs = LastStepMs; stats.PeakStepMs = PeakStepMs;
        stats.FailedWriteBacks = FailedWriteBacks;
        return stats;
    }

    // ---------------- 对外转发 ----------------

    XJPhysicsSystem::XJPhysicsSystem(XJScene& scene, XJPhysicsWorldConfig config)
        : mImpl(std::make_unique<Impl>(scene, config))
    {
    }

    void XJPhysicsSystem::CollectDebugLines(const glm::dvec3& eye, XJPhysicsDebugFrame& frame) {
        mImpl->CollectDebugLines(eye,frame);
    }


    void XJPhysicsSystem::BuildPreviewWire(XJScene& scene, XJPhysicsDebugFrame& frame)
    {
        // Snapshot authored shapes without stepping or writing back transforms.
        frame.Lines.clear(); frame.Dropped = 0;
        XJPhysicsWorld preview;
        if (preview.Initialize({}) != XJPhysicsResult::Success) return;
        for (const auto& entry : scene.GetEntities()) {
            auto* entity = entry.second.get();
            if (!entity || !entity->IsValid() || scene.IsPendingDestroy(entity->GetEcsEntity())) continue;
            if (entity->HasComponent<XJCharacterControllerComponent>()) {
                const auto& c = entity->GetComponent<XJCharacterControllerComponent>();
                if (c.Enabled && c.IsValid()) {
                    XJPhysicsWorld::XJCharacterId id{};
                    preview.CreateCharacter(ReadWorldPose(*entity).Position,c.Radius,c.HalfHeight,
                        c.MaxSlopeAngleDegrees,c.StepHeight,c.SnapToGroundDistance,id);
                }
            } else if (entity->HasComponent<XJColliderComponent>()) {
                XJPhysicsBodyDesc desc;
                bool missing=false; std::string error;
                if (BuildBodyDesc(*entity,desc,missing,error)) {
                    XJPhysicsBodyId id;
                    preview.CreateBody(desc,id);
                }
            }
        }
        preview.CollectDebugLines(glm::dvec3(0),frame);
    }

    XJPhysicsSystem::~XJPhysicsSystem()
    {
        // Impl 的析构会调 Destroy()，这里不用重复
    }

    void XJPhysicsSystem::OnCreate()
    {
        mImpl->Create();
    }

    void XJPhysicsSystem::OnFixedUpdate(float fixedDeltaTime)
    {
        mImpl->FixedUpdate(fixedDeltaTime);
    }

    void XJPhysicsSystem::OnDestroy()
    {
        mImpl->Destroy();
    }

    void XJPhysicsSystem::MarkPhysicsDirty(XJEntity& entity)
    {
        if (!entity.IsValid())
            return;
        mImpl->MarkDirty(entity.GetEcsEntity());
    }

    bool XJPhysicsSystem::RequestTeleport(XJEntity& entity,
        const glm::dvec3& position, const glm::dquat& rotation)
    {
        if (!entity.IsValid())
            return false;
        return mImpl->QueueTeleport(entity.GetEcsEntity(), position, rotation);
    }

    XJPhysicsSystem::Statistics XJPhysicsSystem::GetStatistics() const
    {
        return mImpl ? mImpl->BuildStatistics() : Statistics{};
    }

    bool XJPhysicsSystem::EnqueueCommand(const XJPhysicsCommand& command)
    {
        return mImpl ? mImpl->QueueCommand(command) : false;
    }

    XJPhysicsQueryService* XJPhysicsSystem::GetQueryService() const
    {
        return mImpl ? mImpl->GetQuery() : nullptr;
    }

    const std::vector<XJPhysicsContactEvent>& XJPhysicsSystem::GetContactEvents() const
    {
        static const std::vector<XJPhysicsContactEvent> kEmpty;
        return mImpl ? mImpl->GetContactEvents() : kEmpty;
    }

    void XJPhysicsSystem::SetContactEventSink(
        std::function<void(const std::vector<XJPhysicsContactEvent>&)> sink)
    {
        if (mImpl)
            mImpl->SetContactSink(std::move(sink));
    }
}
