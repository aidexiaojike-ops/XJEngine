#include "Physics/XJPhysicsSystem.h"

#include "Physics/XJPhysicsManager.h"
#include "Physics/XJPhysicsDescBuilder.h"
#include "Physics/XJPhysicsQueryService.h"

#include "ECS/XJEntity.h"
#include "ECS/XJScene.h"

#include "ECS/Component/XJColliderComponent.h"
#include "ECS/Component/XJRigidBodyComponent.h"
#include "ECS/Component/XJTransformComponent.h"
#include "ECS/Component/XJCharacterControllerComponent.h"
#include "ECS/Component/XJPhysicsJointComponent.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <memory>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <spdlog/spdlog.h>

namespace XJ
{
    namespace
    {
        template<class T>
        XJUUID ComponentId(XJEntity& entity)
        {
            return entity.HasComponent<T>() ? entity.GetComponent<T>().XJGetUUID() : XJUUID{0};
        }
    }

    class XJPhysicsSystem::Impl
    {
    public:
        Impl(XJScene& scene, XJPhysicsWorldConfig config)
            : Scene(scene), SceneLifetime(scene.GetLifetimeToken()), Config(std::move(config)) {}

        ~Impl() { Destroy(); }

        void Create();
        void Destroy();
        void FixedUpdate(float dt);
        void SyncStructure();
        void SyncEntity(XJEntity& entity);
        void SyncJoints();
        void WriteBackTransforms(float dt);
        void OnBeforeEntityDestroy(XJEntity& entity);

        bool IsEntityAlive(XJUUID id) const
        {
            if (SceneLifetime.expired())
                return false;
            auto* entity = Scene.FindEntityByUUID(id);
            return entity && entity->IsValid() && !Scene.IsPendingDestroy(entity->GetEcsEntity());
        }

        bool Owns(const XJEntity& entity) const
        {
            return !SceneLifetime.expired() && entity.IsValid() &&
                   Scene.GetEntity(entity.GetEcsEntity()) == &entity;
        }

        XJScene& Scene;
        std::weak_ptr<void> SceneLifetime;
        XJPhysicsWorldConfig Config;
        XJPhysicsManager Manager;
        entt::connection DestroyConnection;
        uint64_t LastStructureRevision = 0;
        std::unordered_set<XJUUID> DirtyEntities;

        // 只缓存 ECS 的组件身份和上次尝试的缩放。所有物理句柄都归 Manager 所有。
        struct ComponentBinding
        {
            XJUUID Collider{0}, RigidBody{0}, Character{0}, Transform{0};
            bool Enabled = true;
            glm::dvec3 LastScale{1.0};
            bool WarnedWriteBack = false;
        };
        std::unordered_map<XJUUID, ComponentBinding> Bindings;

        struct JointBinding
        {
            XJUUID ComponentId{0};
            XJJointSettings Settings;
            bool Seen = false;
        };
        std::unordered_map<XJUUID, JointBinding> JointBindings;
        std::unordered_set<XJUUID> WarnedJoint;
        std::function<void(const std::vector<XJPhysicsContactEvent>&)> ContactSink;
        std::vector<XJPhysicsRawContact> RawContacts;
        std::vector<XJPhysicsContactEvent> ContactEvents;
        double LastStepMs = 0.0, PeakStepMs = 0.0;
        uint64_t FailedWriteBacks = 0;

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

        std::unordered_map<SubShapePairKey, ActiveContact, SubShapePairKeyHash>
            ActiveContacts;

        std::map<std::pair<uint64_t, uint64_t>, ActiveContact> PreviousPairs;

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

            for (const auto& pair : representative)
            {
                if (!IsEntityAlive(pair.second.EntityA) || !IsEntityAlive(pair.second.EntityB))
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
                if (representative.contains(pair.first) || !IsEntityAlive(pair.second.EntityA) || !IsEntityAlive(pair.second.EntityB))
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

            if (!Manager.ResolveBodyEntity(raw.BodyA, entityA) || !Manager.ResolveBodyEntity(raw.BodyB, entityB))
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
    };

    void XJPhysicsSystem::Impl::Create()
    {
        if (Manager.IsInitialized())
            return;
        if (SceneLifetime.expired())
        {
            spdlog::error("Cannot initialize physics after scene destruction.");
            throw std::runtime_error("Physics scene expired");
        }

        const auto result = Manager.Initialize(Config, [this](XJUUID id) { return IsEntityAlive(id); });
        if (result != XJPhysicsResult::Success)
        {
            // Scheduler 会回滚本轮已经创建的系统，避免脚本在无物理世界时启动。
            spdlog::error("Physics initialization failed: {}", XJPhysicsResultToString(result));
            throw std::runtime_error("Physics initialization failed");
        }

        DestroyConnection = Scene.BeforeEntityDestroy().connect<&Impl::OnBeforeEntityDestroy>(*this);
        SyncStructure();
        SyncJoints();
    }

    void XJPhysicsSystem::Impl::Destroy()
    {
        if (!SceneLifetime.expired() && DestroyConnection)
            DestroyConnection.release();
        DestroyConnection = {};
        ContactSink = {};
        Manager.Shutdown();
        DirtyEntities.clear();
        Bindings.clear();
        JointBindings.clear();
        WarnedJoint.clear();
        ActiveContacts.clear();
        PreviousPairs.clear();
        RawContacts.clear();
        ContactEvents.clear();
        LastStructureRevision = 0;
        LastStepMs = PeakStepMs = 0.0;
        FailedWriteBacks = 0;
    }

    void XJPhysicsSystem::Impl::OnBeforeEntityDestroy(XJEntity& entity)
    {
        // 通知中只撤销 ECS 绑定。约束和刚体在下次 Step 前按依赖顺序释放。
        const auto id = entity.XJGetUUID();
        Manager.RequestDestroy(id);
        DirtyEntities.erase(id);
        Bindings.erase(id);
        JointBindings.erase(id);
        WarnedJoint.erase(id);
    }

    void XJPhysicsSystem::Impl::SyncStructure()
    {
        // 先清空上一轮销毁请求，避免同一 UUID 的新实体接收旧对象的命令。
        Manager.FlushPendingChanges();
        const auto revision = Scene.GetStructureRevision();
        if (revision != LastStructureRevision)
        {
            LastStructureRevision = revision;
            for (const auto& [ecsId, entity] : Scene.GetEntities())
            {
                if (!entity || !entity->IsValid() || Scene.IsPendingDestroy(ecsId))
                    continue;
                const auto id = entity->XJGetUUID();
                const auto collider = ComponentId<XJColliderComponent>(*entity);
                const auto body = ComponentId<XJRigidBodyComponent>(*entity);
                const auto character = ComponentId<XJCharacterControllerComponent>(*entity);
                if (!collider && !body && !character)
                {
                    if (Bindings.erase(id))
                        Manager.RequestDestroy(id);
                    DirtyEntities.erase(id);
                    continue;
                }

                const auto transform = ComponentId<XJTransformComponent>(*entity);
                auto [it, added] = Bindings.try_emplace(id);
                auto& binding = it->second;
                if (added || binding.Collider != collider || binding.RigidBody != body ||
                    binding.Character != character || binding.Transform != transform)
                {
                    binding.Collider = collider;
                    binding.RigidBody = body;
                    binding.Character = character;
                    binding.Transform = transform;
                    DirtyEntities.insert(id);
                }
            }
        }

        // Enabled 与父节点缩放变化都不会增加结构版本。只检查已绑定的物理实体。
        for (auto& [id, binding] : Bindings)
        {
            auto* entity = Scene.FindEntityByUUID(id);
            if (!entity || !entity->IsValid() || Scene.IsPendingDestroy(entity->GetEcsEntity()))
            {
                Manager.RequestDestroy(id);
                DirtyEntities.erase(id);
                continue;
            }

            const bool enabled = binding.Character
                ? entity->GetComponent<XJCharacterControllerComponent>().Enabled
                : !binding.RigidBody || entity->GetComponent<XJRigidBodyComponent>().Enabled;
            if (enabled != binding.Enabled)
            {
                binding.Enabled = enabled;
                DirtyEntities.insert(id);
            }
            if (!enabled || (!binding.Character && !binding.Collider))
            {
                if (DirtyEntities.erase(id))
                {
                    Manager.RequestDestroy(id);
                    if (enabled)
                        spdlog::warn("RigidBody requires a collider, entity={}", uint64_t(id));
                }
                continue;
            }

            if (!binding.Character && binding.Transform)
            {
                glm::dvec3 scale{1.0};
                if (entity->GetComponent<XJTransformComponent>().ReadLossyWorldScale(scale) == XJTransformStatus::Success &&
                    glm::any(glm::greaterThan(glm::abs(scale - binding.LastScale), glm::dvec3(1.0e-4))))
                {
                    binding.LastScale = scale;
                    DirtyEntities.insert(id);
                }
            }
        }

        // 先回收移除或禁用的对象，再为本步新增的实体申请容量。
        Manager.FlushPendingChanges();
        for (const auto& id : DirtyEntities)
        {
            if (Bindings.contains(id) && IsEntityAlive(id))
                SyncEntity(*Scene.FindEntityByUUID(id));
        }
        DirtyEntities.clear();
    }

    void XJPhysicsSystem::Impl::SyncEntity(XJEntity& entity)
    {
        const auto id = entity.XJGetUUID();
        XJPhysicsBuildResult build;
        XJPhysicsResult result = XJPhysicsResult::InvalidArgument;
        if (entity.HasComponent<XJCharacterControllerComponent>())
        {
            XJPhysicsCharacterDesc desc;
            build = XJPhysicsDescBuilder::BuildCharacter(entity, desc);
            if (build.IsSuccess())
                result = Manager.RebuildCharacter(id, desc);
        }
        else
        {
            XJPhysicsBodyDesc desc;
            build = XJPhysicsDescBuilder::BuildBody(entity, desc);
            if (build.IsSuccess())
                result = Manager.RebuildBody(id, desc);
        }

        if (!build.IsSuccess())
            spdlog::warn("Invalid physics configuration, entity={}: {}", uint64_t(id), build.Message);
        else if (result != XJPhysicsResult::Success)
            spdlog::warn("Physics creation failed, entity={}: {}", uint64_t(id), XJPhysicsResultToString(result));
        else
            Bindings.at(id).WarnedWriteBack = false;
    }

    void XJPhysicsSystem::Impl::SyncJoints()
    {
        for (auto& [id, binding] : JointBindings)
            binding.Seen = false;

        // 依赖两端的实际刚体。刚体重建时 Manager 已拆除关联关节，即使配置相同也要重新绑定。
        for (auto ecsId : Scene.XJGetEcsRegistry().view<XJPhysicsJointComponent>())
        {
            auto* a = Scene.GetEntity(ecsId);
            if (!a || !a->IsValid() || !a->IsActiveInHierarchy())
                continue;
            const auto owner = a->XJGetUUID();
            const auto& component = a->GetComponent<XJPhysicsJointComponent>();
            const auto& settings = component.Settings;
            if (!settings.Enabled || !Manager.HasBody(owner) || !Manager.HasBody(settings.OtherEntity))
                continue;

            auto* b = Scene.FindEntityByUUID(settings.OtherEntity);
            if (!b || !b->IsActiveInHierarchy())
                continue;

            auto old = JointBindings.find(owner);
            if (old != JointBindings.end() && Manager.HasJoint(owner) &&
                old->second.ComponentId == component.XJGetUUID() && old->second.Settings == settings)
            {
                old->second.Seen = true;
                continue;
            }

            XJPhysicsJointDesc desc;
            const auto build = XJPhysicsDescBuilder::BuildJoint(*a, *b, desc);
            if (!build.IsSuccess())
            {
                if (WarnedJoint.insert(owner).second)
                    spdlog::warn("Invalid joint on entity {}: {}", uint64_t(owner), build.Message);
                continue;
            }

            if (Manager.HasJoint(owner))
                Manager.DestroyJoint(owner);
            const auto result = Manager.CreateJoint(owner, desc);
            if (result != XJPhysicsResult::Success)
            {
                if (WarnedJoint.insert(owner).second)
                    spdlog::warn("Joint creation failed, entity={}: {}", uint64_t(owner), XJPhysicsResultToString(result));
                continue;
            }
            JointBindings.insert_or_assign(owner, JointBinding{component.XJGetUUID(), settings, true});
            WarnedJoint.erase(owner);
        }

        std::erase_if(JointBindings, [this](const auto& entry)
        {
            if (entry.second.Seen)
                return false;
            Manager.DestroyJoint(entry.first);
            return true;
        });
    }

    void XJPhysicsSystem::Impl::WriteBackTransforms(float dt)
    {
        for (auto& [id, binding] : Bindings)
        {
            auto* entity = Scene.FindEntityByUUID(id);
            if (!entity || !entity->IsValid() || Scene.IsPendingDestroy(entity->GetEcsEntity()))
                continue;

            glm::dvec3 position{};
            glm::dquat rotation{1.0, 0.0, 0.0, 0.0};
            // 重建失败时旧刚体仍然有效，写回权限以 Manager 中的实际对象为准。
            XJMotionType motion;
            if (Manager.GetBodyMotionType(id, motion))
            {
                if (motion != XJMotionType::Dynamic || !Manager.GetBodyPose(id, position, rotation))
                    continue;
            }
            else if (binding.Character && Manager.HasCharacter(id))
            {
                const auto& c = entity->GetComponent<XJCharacterControllerComponent>();
                const glm::dvec3 desired{c.DesiredVelocityX, c.DesiredVelocityY, c.DesiredVelocityZ};
                if (!Manager.UpdateCharacter(id, desired, c.GravityFactor, dt) ||
                    !Manager.GetCharacterPose(id, position, rotation))
                    continue;
            }
            else
                continue;

            if (!binding.Transform)
                continue;
            const auto status = entity->GetComponent<XJTransformComponent>().TrySetWorldPose(position, rotation);
            if (status == XJTransformStatus::Success)
                continue;
            ++FailedWriteBacks;
            if (!std::exchange(binding.WarnedWriteBack, true))
                spdlog::warn("Physics write-back failed, entity={}, status={}", uint64_t(id), int(status));
        }
    }

    void XJPhysicsSystem::Impl::FixedUpdate(float dt)
    {
        if (SceneLifetime.expired() || !Manager.IsInitialized())
            return;

        const auto start = std::chrono::steady_clock::now();
        SyncStructure();
        SyncJoints();

        // 旧 BodyId 可能不会再收到 Removed。保留 PreviousPairs 供实体级 Exit 判定。
        std::erase_if(ActiveContacts, [this](const auto& entry)
        {
            XJUUID id{0};
            return !Manager.ResolveBodyEntity(entry.first.BodyA, id) ||
                   !Manager.ResolveBodyEntity(entry.first.BodyB, id);
        });

        const auto result = Manager.Step(dt);
        if (result != XJPhysicsResult::Success)
        {
            ContactEvents.clear();
            spdlog::error("Physics step failed: {}", XJPhysicsResultToString(result));
            return;
        }
        WriteBackTransforms(dt);
        Manager.TakeRawContacts(RawContacts);
        ProcessContacts();
        if (ContactSink)
            ContactSink(ContactEvents);

        LastStepMs = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count();
        PeakStepMs = std::max(PeakStepMs, LastStepMs);
    }

    XJPhysicsSystem::XJPhysicsSystem(XJScene& scene, XJPhysicsWorldConfig config)
        : mImpl(std::make_unique<Impl>(scene, std::move(config))) {}

    XJPhysicsSystem::~XJPhysicsSystem() = default;

    void XJPhysicsSystem::OnCreate() { mImpl->Create(); }
    void XJPhysicsSystem::OnFixedUpdate(float dt) { mImpl->FixedUpdate(dt); }
    void XJPhysicsSystem::OnDestroy() { mImpl->Destroy(); }

    void XJPhysicsSystem::MarkPhysicsDirty(XJEntity& entity)
    {
        if (mImpl->Owns(entity))
            mImpl->DirtyEntities.insert(entity.XJGetUUID());
    }

    bool XJPhysicsSystem::RequestTeleport(XJEntity& entity,
        const glm::dvec3& position, const glm::dquat& rotation)
    {
        if (!mImpl->Owns(entity))
            return false;
        XJPhysicsCommand command;
        command.Type = XJPhysicsCommandType::Teleport;
        command.Entity = entity.XJGetUUID();
        command.Position = position;
        command.Rotation = rotation;
        return EnqueueCommand(command);
    }

    bool XJPhysicsSystem::EnqueueCommand(const XJPhysicsCommand& command)
    {
        return mImpl->Manager.EnqueueCommand(command);
    }

    XJPhysicsQueryService* XJPhysicsSystem::GetQueryService() const
    {
        return mImpl->Manager.GetQueryService();
    }

    const std::vector<XJPhysicsContactEvent>& XJPhysicsSystem::GetContactEvents() const
    {
        return mImpl->ContactEvents;
    }

    void XJPhysicsSystem::SetContactEventSink(
        std::function<void(const std::vector<XJPhysicsContactEvent>&)> sink)
    {
        mImpl->ContactSink = std::move(sink);
    }

    XJPhysicsSystem::Statistics XJPhysicsSystem::GetStatistics() const
    {
        auto stats = mImpl->Manager.GetStatistics();
        stats.DirtyEntities = static_cast<uint32_t>(mImpl->DirtyEntities.size());
        stats.LastStepMs = mImpl->LastStepMs;
        stats.PeakStepMs = mImpl->PeakStepMs;
        stats.FailedWriteBacks = mImpl->FailedWriteBacks;
        return stats;
    }

    void XJPhysicsSystem::CollectDebugLines(const glm::dvec3& eye, XJPhysicsDebugFrame& frame)
    {
        mImpl->Manager.CollectDebugLines(eye, frame);
    }

    void XJPhysicsSystem::BuildPreviewWire(XJScene& scene, XJPhysicsDebugFrame& frame,
        const XJPhysicsWorldConfig& config)
    {
        frame.Lines.clear();
        frame.Dropped = 0;
        // 预览复用创建流程，但不连接场景信号、不步进、不写回 Transform。
        Impl preview(scene, config);
        if (preview.Manager.Initialize(config) != XJPhysicsResult::Success)
            return;
        preview.SyncStructure();
        preview.Manager.CollectDebugLines(glm::dvec3(0.0), frame);
    }
}
