#ifndef XJ_CHARACTER_SETTINGS_H
#define XJ_CHARACTER_SETTINGS_H

#include <cmath>

namespace XJ
{
    // Authored settings only. Movement input belongs to the runtime component.
    struct XJCharacterSettings
    {
        float Radius = 0.3f;
        float HalfHeight = 0.6f;
        float MaxSlopeAngleDegrees = 50.0f;
        float StepHeight = 0.3f;
        float SnapToGroundDistance = 0.3f;
        float GravityFactor = 1.0f;
        bool Enabled = true;

        bool IsValid() const
        {
            return std::isfinite(Radius) && Radius > 0 &&
                std::isfinite(HalfHeight) && HalfHeight > 0 &&
                MaxSlopeAngleDegrees > 0 && MaxSlopeAngleDegrees < 90 &&
                std::isfinite(StepHeight) && StepHeight >= 0 &&
                std::isfinite(SnapToGroundDistance) && SnapToGroundDistance >= 0 &&
                std::isfinite(GravityFactor) && GravityFactor >= 0;
        }
    };
}

#endif