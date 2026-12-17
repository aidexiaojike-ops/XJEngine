#ifndef XJ_PHYSICS_FACTORY_H
#define XJ_PHYSICS_FACTORY_H

#include "Physics/XJPhysicsCreationTypes.h"

#include <memory>

namespace XJ
{
    class XJPhysicsWorld;

    class XJPhysicsFactory final//创建和验证
    {
        public:
            XJPhysicsFactory() = delete;

            // ---------------- World ----------------

            [[nodiscard]]
            static XJPhysicsResult CreateWorld(const XJPhysicsWorldConfig& config, std::unique_ptr<XJPhysicsWorld>& outWorld);

            // ---------------- Body ----------------

            [[nodiscard]]
            static XJPhysicsResult CreateBody(XJPhysicsWorld& world, const XJPhysicsBodyDesc& desc, XJPhysicsBodyId& outBodyId);

            // ---------------- Character ----------------

            [[nodiscard]]
            static XJPhysicsResult CreateCharacter(XJPhysicsWorld& world, const XJPhysicsCharacterDesc& desc, XJPhysicsCharacterId& outCharacterId);

            // ---------------- Joint ----------------

            [[nodiscard]]
            static XJPhysicsResult CreateJoint(XJPhysicsWorld& world, const XJPhysicsResolvedJointDesc& desc, XJPhysicsJointId& outJointId);

            // ---------------- Validation ----------------
            [[nodiscard]]
            static XJPhysicsResult ValidateBody(const XJPhysicsBodyDesc& desc);

            [[nodiscard]]
            static XJPhysicsResult ValidateCharacter(const XJPhysicsCharacterDesc& desc);

            [[nodiscard]]
            static XJPhysicsResult ValidateJoint(const XJPhysicsResolvedJointDesc& desc);
    };
}

#endif