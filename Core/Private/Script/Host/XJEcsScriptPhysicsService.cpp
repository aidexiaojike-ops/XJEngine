#include "Script/Host/XJEcsScriptPhysicsService.h"

#include "ECS/Component/XJTransformComponent.h"
#include "Physics/XJPhysicsQueryService.h"
#include "Physics/XJPhysicsSystem.h"

#include "ECS/Component/XJCharacterControllerComponent.h"
#include "ECS/XJEntity.h"
#include "ECS/XJScene.h"
#include <cmath>
#include <limits>

#include <spdlog/spdlog.h>

#include <optional>
#include <utility>

namespace XJ
{
    XJEcsScriptPhysicsService::XJEcsScriptPhysicsService(XJScene& scene,
        XJPhysicsSystem* physics)
        : mScene(scene), mPhysics(physics)
    {
    }

    XJPhysicsQueryService* XJEcsScriptPhysicsService::GetQuery() const
    {
        // OnCreate 之前、或 OnDestroy 之后，查询门面不可用。
        return mPhysics ? mPhysics->GetQueryService() : nullptr;
    }

    void XJEcsScriptPhysicsService::SetCurrentCaller(XJUUID owner, XJUUID slotId)
    {
        mCurrentCaller.Owner = static_cast<uint64_t>(owner);
        mCurrentCaller.Slot = static_cast<uint64_t>(slotId);
    }

    void XJEcsScriptPhysicsService::MarkBodyDirty(XJUUID owner)
    {
        if (mPhysics)
            if (auto* entity = mScene.FindEntityByUUID(owner)) mPhysics->MarkPhysicsDirty(*entity);
    }

    namespace
    {
        // 脚本侧的 Vec3 是 double，物理层也用 dvec3，这里只是字段搬移。
        inline glm::dvec3 ToGlm(XJScriptVec3 value)
        {
            return glm::dvec3(value.X, value.Y, value.Z);
        }
    }

    XJUUID XJEcsScriptPhysicsService::Raycast(XJScriptVec3 origin,
        XJScriptVec3 direction, double maxDistance, uint32_t layerMask)
    {
        const XJPhysicsQueryService* query = GetQuery();
        if (!query)
            return XJUUID(0);

        std::optional<XJPhysicsHit> hit;
        const XJPhysicsResult result =
            query->Raycast(ToGlm(origin), ToGlm(direction), maxDistance, layerMask, hit);

        // 注意：参数非法和"没打中"都返回 0，脚本侧无法区分。
        // 这是刻意的——脚本要做的是"有没有打到"，参数错误由 warn 日志暴露。
        if (result != XJPhysicsResult::Success)
            return XJUUID(0);

        return hit.has_value() ? hit->Entity : XJUUID(0);
    }

    uint32_t XJEcsScriptPhysicsService::OverlapSphere(XJScriptVec3 center,
        double radius, uint32_t layerMask)
    {
        // 每次查询前清掉当前调用者的旧结果，
        // 否则 OverlapEntityAt 可能读到上一次的残留数据。
        std::vector<XJUUID>& cache = mOverlapCache[mCurrentCaller];
        cache.clear();

        const XJPhysicsQueryService* query = GetQuery();
        if (!query)
            return 0;

        if (query->OverlapSphere(ToGlm(center), radius, layerMask, cache) !=
            XJPhysicsResult::Success)
        {
            cache.clear();
            return 0;
        }

        return static_cast<uint32_t>(cache.size());
    }

    XJUUID XJEcsScriptPhysicsService::OverlapEntityAt(uint32_t index)
    {
        const auto it = mOverlapCache.find(mCurrentCaller);
        if (it == mOverlapCache.end())
            return XJUUID(0);

        return index < it->second.size() ? it->second[index] : XJUUID(0);
    }

    bool XJEcsScriptPhysicsService::Enqueue(XJPhysicsCommandType type, XJUUID entity,
        const glm::dvec3& vector, const glm::dvec3& position,
        const glm::dquat& rotation)
    {
        if (!mPhysics)
        {
            spdlog::warn("Script physics command ignored: no physics system.");
            return false;
        }

        if (entity == XJUUID(0))
            return false;

        XJPhysicsCommand command;
        command.Type = type;
        command.Entity = entity;
        command.Vector = vector;
        command.Position = position;
        command.Rotation = rotation;

        // 只入队，不直接改物理世界。
        // 脚本在 FixedUpdate/OnUpdate 里调用时，物理世界可能正处于被遍历的状态。
        return mPhysics->EnqueueCommand(command);
    }

    bool XJEcsScriptPhysicsService::AddForce(XJUUID entity, XJScriptVec3 force)
    {
        return Enqueue(XJPhysicsCommandType::AddForce, entity, ToGlm(force),
            glm::dvec3(0.0), glm::dquat(1.0, 0.0, 0.0, 0.0));
    }

    bool XJEcsScriptPhysicsService::AddImpulse(XJUUID entity, XJScriptVec3 impulse)
    {
        return Enqueue(XJPhysicsCommandType::AddImpulse, entity, ToGlm(impulse),
            glm::dvec3(0.0), glm::dquat(1.0, 0.0, 0.0, 0.0));
    }

    bool XJEcsScriptPhysicsService::Teleport(XJUUID entity,
        XJScriptVec3 position, XJScriptVec3 rotationEulerDegrees)
    {
        // 欧拉角 -> 四元数，和引擎其他地方的旋转约定一致。
        const glm::dquat rotation =
            XJTransformComponent::RotationFromEulerXYZ(ToGlm(rotationEulerDegrees));

        return Enqueue(XJPhysicsCommandType::Teleport, entity,
            glm::dvec3(0.0), ToGlm(position), rotation);
    }

    bool XJEcsScriptPhysicsService::SetLinearVelocity(XJUUID entity,
        XJScriptVec3 velocity)
    {
        return Enqueue(XJPhysicsCommandType::SetLinearVelocity, entity, ToGlm(velocity),
            glm::dvec3(0.0), glm::dquat(1.0, 0.0, 0.0, 0.0));
    }

    void XJEcsScriptPhysicsService::PushContactEvent(const XJPhysicsContactEvent& event)
    {
        mContactEvents[event.EntityA].push_back(event);
        if (event.EntityB != event.EntityA)
            mContactEvents[event.EntityB].push_back(event);
    }

    uint32_t XJEcsScriptPhysicsService::ContactEventCount() const
    {
        const auto it = mContactEvents.find(mCurrentCaller.Owner);
        return it == mContactEvents.end() ? 0u : static_cast<uint32_t>(it->second.size());
    }

    bool XJEcsScriptPhysicsService::ContactEventAt(uint32_t index,
        XJPhysicsContactEvent& outEvent) const
    {
        const auto it = mContactEvents.find(mCurrentCaller.Owner);
        if (it == mContactEvents.end() || index >= it->second.size())
            return false;

        outEvent = it->second[index];
        return true;
    }

    void XJEcsScriptPhysicsService::ClearContactEvents()
    {
        mContactEvents.clear();
    }

    bool XJEcsScriptPhysicsService::MoveCharacter(XJUUID owner, XJScriptVec3 v)
    {
        // 脚本 Vec3 是 double，组件存 float；缩窄前拒绝非有限值和越界值。
        constexpr double limit = (std::numeric_limits<float>::max)();
        if (!mPhysics || !v.IsFinite() || std::abs(v.X) > limit ||
            std::abs(v.Y) > limit || std::abs(v.Z) > limit) return false;
    
        auto* entity = mScene.FindEntityByUUID(owner);
        if (!entity || !entity->IsValid() || mScene.IsPendingDestroy(entity->GetEcsEntity()) ||
            !entity->HasComponent<XJCharacterControllerComponent>()) return false;
    
        auto& c = entity->GetComponent<XJCharacterControllerComponent>();
        if (!c.Enabled) return false;
        c.DesiredVelocityX = static_cast<float>(v.X);
        c.DesiredVelocityY = static_cast<float>(v.Y);
        c.DesiredVelocityZ = static_cast<float>(v.Z);
        return true;
    }
}
