#ifndef XJ_PHYSICS_JOINT_COMPONENT_H
#define XJ_PHYSICS_JOINT_COMPONENT_H

#include "ECS/XJComponent.h"
#include "Physics/XJPhysicsTypes.h"
#include "Physics/XJJointSettings.h"

#include <glm/vec3.hpp>

namespace XJ
{

    class XJPhysicsJointComponent : public XJComponent 
    {
        public:
            XJJointSettings Settings;
    };
}

#endif