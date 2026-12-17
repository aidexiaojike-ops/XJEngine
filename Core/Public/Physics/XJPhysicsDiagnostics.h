#ifndef XJ_PHYSICS_DIAGNOSTICS_H
#define XJ_PHYSICS_DIAGNOSTICS_H

#include <glm/glm.hpp>
#include <cstdint>
#include <vector>
namespace XJ
{
    struct XJPhysicsDebugLine { glm::dvec3 A, B; glm::u8vec4 Color; };

    struct XJPhysicsDebugFrame
    {
        static constexpr uint32_t MaxLines=16384;
        std::vector<XJPhysicsDebugLine> Lines;
        uint32_t Dropped=0;
    };

    struct XJPhysicsStatistics
    {
        uint32_t BodyCount=0, PendingTeleports=0, DirtyEntities=0;
        uint64_t TotalSteps=0, FailedWriteBacks=0;
        uint32_t ActiveBodies=0, Characters=0;
        double LastStepMs=0, PeakStepMs=0;
    };
}

#endif