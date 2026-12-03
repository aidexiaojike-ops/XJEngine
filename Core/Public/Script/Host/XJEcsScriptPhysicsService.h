#ifndef XJ_ECS_SCRIPT_PHYSICS_SERVICE_H
#define XJ_ECS_SCRIPT_PHYSICS_SERVICE_H

#include "Script/Host/XJScriptHostServices.h"
#include "Physics/XJPhysicsEntityTypes.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>

#include <functional>
#include <unordered_map>
#include <vector>

namespace XJ
{
    class XJScene;
    class XJPhysicsSystem;
    class XJPhysicsQueryService;

    // 把脚本请求翻译成引擎调用。
    //
    // 依赖 XJPhysicsSystem 而不是 XJPhysicsQueryService：
    // 物理世界的创建发生在 Scheduler 的 OnCreate，而本服务在构造 ScriptSystem 时
    // 就需要注入。持有系统指针可以在每次调用时现取查询门面，避免"服务构造时
    // 世界还不存在"的时序问题。
    class XJEcsScriptPhysicsService final : public IXJScriptPhysicsService
    {
        public:
            explicit XJEcsScriptPhysicsService(XJScene& scene,
                XJPhysicsSystem* physics);

            XJUUID Raycast(XJScriptVec3 origin, XJScriptVec3 direction,
                double maxDistance, uint32_t layerMask) override;
            uint32_t OverlapSphere(XJScriptVec3 center, double radius,
                uint32_t layerMask) override;
            XJUUID OverlapEntityAt(uint32_t index) override;

            bool AddForce(XJUUID entity, XJScriptVec3 force) override;
            bool AddImpulse(XJUUID entity, XJScriptVec3 impulse) override;
            bool Teleport(XJUUID entity, XJScriptVec3 position,
                XJScriptVec3 rotationEulerDegrees) override;
            bool SetLinearVelocity(XJUUID entity, XJScriptVec3 velocity) override;

            void PushContactEvent(const XJPhysicsContactEvent& event) override;
            uint32_t ContactEventCount() const override;
            bool ContactEventAt(uint32_t index, XJPhysicsContactEvent& outEvent) const override;
            void ClearContactEvents() override;

            void SetCurrentCaller(XJUUID owner, XJUUID slotId) override;
            void MarkBodyDirty(XJUUID owner) override;

            bool MoveCharacter(XJUUID owner, XJScriptVec3 velocity) override;

        private:
            // 每个调用者的"最后一次 OverlapSphere 结果"。
            // key 由 owner + slot 组成：同一实体的两个脚本槽位互不干扰。
            struct CallerKey
            {
                uint64_t Owner = 0;
                uint64_t Slot = 0;

                bool operator==(const CallerKey& other) const
                {
                    return Owner == other.Owner && Slot == other.Slot;
                }
            };

            struct CallerKeyHash
            {
                size_t operator()(const CallerKey& key) const
                {
                    size_t hash = key.Owner;
                    hash = hash * 31u ^ key.Slot;
                    return hash;
                }
            };

            XJPhysicsQueryService* GetQuery() const;

            bool Enqueue(XJPhysicsCommandType type, XJUUID entity,
                const glm::dvec3& vector, const glm::dvec3& position,
                const glm::dquat& rotation);
            XJScene& mScene;
            XJPhysicsSystem* mPhysics = nullptr;

            CallerKey mCurrentCaller{};
            std::unordered_map<CallerKey, std::vector<XJUUID>, CallerKeyHash>
                mOverlapCache;

            std::unordered_map<uint64_t, std::vector<XJPhysicsContactEvent>> mContactEvents;
    };
}

#endif
