#ifndef XJ_PHYSICS_DESC_BUILDER_H
#define XJ_PHYSICS_DESC_BUILDER_H

#include "Physics/XJPhysicsCreationTypes.h"

namespace XJ
{
    class  XJEntity;

    class XJPhysicsDescBuilder final
    {
        public:
            XJPhysicsDescBuilder() = delete;

            [[nodiscard]]
            static XJPhysicsBuildResult BuildBody(XJEntity& entity, XJPhysicsBodyDesc& outDesc);

            [[nodiscard]]
            static XJPhysicsBuildResult BuildCharacter(XJEntity& entity, XJPhysicsCharacterDesc& outDesc);

            [[nodiscard]]
            static XJPhysicsBuildResult BuildJoint(XJEntity& entityA, XJEntity& entityB, XJPhysicsJointDesc& outDesc);

    };

}


#endif
