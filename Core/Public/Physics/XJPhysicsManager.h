#pragma once

#include "Physics/XJPhysicsCreationTypes.h"
#include "Physics/XJPhysicsDiagnostics.h"

#include <functional>
#include <memory>
#include <vector>

namespace XJ
{
    class XJPhysicsQueryService;

    class XJPhysicsManager final
    {
        public:
            using EntityValidator = std::function<bool(XJUUID)>;

            XJPhysicsManager();
            ~XJPhysicsManager();

            XJPhysicsManager(const XJPhysicsManager&) = delete;
            XJPhysicsManager& operator=(const XJPhysicsManager&) = delete;

            // ---------------- Lifecycle ----------------

            [[nodiscard]]
            XJPhysicsResult Initialize(const XJPhysicsWorldConfig& config, EntityValidator validator = {});//初始化
            void Shutdown();
            bool IsInitialized() const;

            // ---------------- Body ----------------

            [[nodiscard]]
            XJPhysicsResult CreateBody(XJUUID entity, const XJPhysicsBodyDesc& desc);

            [[nodiscard]]
            XJPhysicsResult RebuildBody(XJUUID entity, const XJPhysicsBodyDesc& desc);

            bool HasBody(XJUUID entity) const;
            bool GetBodyPose(XJUUID entity, glm::dvec3& position, glm::dquat& rotation) const;
            bool GetBodyMotionType(XJUUID entity, XJMotionType& outType) const;

            // ---------------- Character ----------------

            [[nodiscard]]
            XJPhysicsResult CreateCharacter(XJUUID entity, const XJPhysicsCharacterDesc& desc);

            [[nodiscard]]
            XJPhysicsResult RebuildCharacter(XJUUID entity, const XJPhysicsCharacterDesc& desc);

            bool HasCharacter(XJUUID entity) const;
            bool UpdateCharacter(XJUUID entity, const glm::dvec3& desiredVelocity, double gravityFactor, double deltaTime);
            bool GetCharacterPose(XJUUID entity, glm::dvec3& position, glm::dquat& rotation) const;

            // ---------------- Joint ----------------

            [[nodiscard]]
            XJPhysicsResult CreateJoint(XJUUID owner, const XJPhysicsJointDesc& desc);
            bool HasJoint(XJUUID owner) const;
            bool DestroyJoint(XJUUID owner);

            // ---------------- Destruction ----------------

            void RequestDestroy(XJUUID entity);

            void FlushPendingChanges();

            void DestroyAll();

            // ---------------- Commands ----------------

            bool EnqueueCommand(
                const XJPhysicsCommand& command);

            // ---------------- Simulation ----------------

            [[nodiscard]]
            XJPhysicsResult Step(double deltaTime);

            // ---------------- Query ----------------

            XJPhysicsQueryService* GetQueryService() const;

            bool ResolveBodyEntity(uint32_t bodyIdValue, XJUUID& outEntity) const;

            // ---------------- Contacts ----------------

            void TakeRawContacts( std::vector<XJPhysicsRawContact>& outContacts);

            // ---------------- Debug / Statistics ----------------

            void CollectDebugLines(const glm::dvec3& eye, XJPhysicsDebugFrame& frame);
            XJPhysicsStatistics GetStatistics() const;

        private:
            class Impl;

            std::unique_ptr<Impl> mImpl;
    };
}