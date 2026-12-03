#ifndef XJ_PHYSICS_JOINT_COMPONENT_H
#define XJ_PHYSICS_JOINT_COMPONENT_H

#include "ECS/XJComponent.h"
#include "Physics/XJPhysicsTypes.h"

#include <glm/vec3.hpp>

namespace XJ
{
    // 关节配置组件。
    //
    // 挂在"任意一方"实体上即可，不要求双方对称。
    // OtherEntity 指向另一端；锚点用世界坐标填写。
    class XJPhysicsJointComponent : public XJComponent
    {
        public:
            XJPhysicsJointType Type = XJPhysicsJointType::Fixed;

            // 另一端实体。本组件所在实体作为 A 端。
            XJUUID OtherEntity{ 0 };

            glm::vec3 WorldAnchor{ 0.0f };
            glm::vec3 OtherWorldAnchor{ 0.0f };

            glm::vec3 HingeAxis{ 0.0f, 1.0f, 0.0f };
            glm::vec3 HingeNormal{ 1.0f, 0.0f, 0.0f };

            float LimitMinRadians = -3.14159265f;
            float LimitMaxRadians = 3.14159265f;

            float MinDistance = -1.0f;
            float MaxDistance = -1.0f;

            bool Enabled = true;
    };
}

#endif