#ifndef XJ_JOINT_SETTING_H
#define XJ_JOINT_SETTING_H

#include "ECS/XJUUID.h"
#include "Physics/XJPhysicsTypes.h"
#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <cmath>


namespace XJ 
{
    struct XJJointSettings
    {
        XJPhysicsJointType Type = XJPhysicsJointType::Fixed;
        XJUUID OtherEntity{0};
        bool Enabled = true;

        glm::vec3 LocalAnchorA{0.f}, LocalAnchorB{0.f};
        glm::vec3 LocalAxisA{1.f, 0.f, 0.f};
        glm::vec3 LocalNormalA{0.f, 1.f, 0.f};
        
        float LimitMinRadians = -glm::pi<float>();
        float LimitMaxRadians = glm::pi<float>();
        float MinDistance = -1.f, MaxDistance = -1.f;

        bool operator==(const XJJointSettings&) const = default;

        // nullptr 表示合法。这里纯校验，无日志、无 ECS、无 Jolt。
        const char* Error() const 
        {
            const auto finite3 = [](glm::vec3 v) 
            { 
                return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
            };

            if (!finite3(LocalAnchorA) || !finite3(LocalAnchorB) ||
                !finite3(LocalAxisA) || !finite3(LocalNormalA) ||
                !std::isfinite(LimitMinRadians) || !std::isfinite(LimitMaxRadians) ||
                !std::isfinite(MinDistance) || !std::isfinite(MaxDistance))
                return "Joint contains non-finite values";
            
            switch (Type) 
            {
                case XJPhysicsJointType::Fixed:
                case XJPhysicsJointType::Point:
                    return nullptr;
                case XJPhysicsJointType::Distance:
                    // -1 交给 Jolt，由创建时两锚点的间距决定该端的默认值。
                    if ((MinDistance < 0 && MinDistance != -1) ||
                        (MaxDistance < 0 && MaxDistance != -1) ||
                        (MinDistance >= 0 && MaxDistance >= 0 && MinDistance > MaxDistance))
                        return "Distance needs -1 (auto) or a non-negative ordered range";
                    return nullptr;
                case XJPhysicsJointType::Hinge: 
                {
                    glm::dvec3 axis{LocalAxisA}, ref{LocalNormalA};
                    if (glm::length(axis) < 1e-6 || glm::length(ref) < 1e-6)
                        return "Hinge axis and reference must be nonzero";
                    if (glm::length(glm::cross(glm::normalize(axis), glm::normalize(ref))) < 1e-4)
                        return "Hinge reference cannot be parallel to its axis";
                    if (LimitMinRadians < -glm::pi<float>() || LimitMinRadians > 0 ||
                        LimitMaxRadians < 0 || LimitMaxRadians > glm::pi<float>() ||
                        LimitMinRadians >= LimitMaxRadians)
                        return "Hinge needs -pi <= min <= 0 <= max <= pi and min < max";
                    return nullptr;
                }
                default: return "Unknown joint type";
            }

        }
    };
}

#endif
