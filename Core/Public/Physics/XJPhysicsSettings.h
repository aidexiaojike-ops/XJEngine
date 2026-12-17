#ifndef XJ_PHYSICS_SETTING_H
#define XJ_PHYSICS_SETTING_H

#include "Physics/XJPhysicsTypes.h"

#include <cmath>
#include <cstdint>

namespace XJ
{
    struct XJPhysicsSettings
    {
        static constexpr uint32_t CurrentVersion = 1;

        XJPhysicsWorldConfig World;

        float FixedDeltaTime = 1.0f / 60.0f;

        uint32_t MaxFixedStepsPerFrame = 8;

        bool IsValid() const
        {
            if (!std::isfinite(FixedDeltaTime) ||
                FixedDeltaTime <= 0.0f ||
                MaxFixedStepsPerFrame == 0)
            {
                return false;
            }

            if (World.MaxBodies == 0 ||
                World.MaxBodyPairs == 0 ||
                World.MaxContactConstraints == 0 ||
                World.TempAllocatorSize == 0)
            {
                return false;
            }

            return
                std::isfinite(World.Gravity.x) &&
                std::isfinite(World.Gravity.y) &&
                std::isfinite(World.Gravity.z);
        }
    };
}

#endif