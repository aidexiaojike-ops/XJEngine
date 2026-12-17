#ifndef XJ_PHYSICS_SETTINGS_SERVICE_H
#define XJ_PHYSICS_SETTINGS_SERVICE_H

#include "Physics/XJPhysicsSettings.h"

#include <filesystem>

namespace XJ
{
    class XJPhysicsSettingsService final
    {
        public:
            static XJPhysicsSettings Load(
                const std::filesystem::path& root);

            static bool Save(
                const std::filesystem::path& root,
                const XJPhysicsSettings& settings);
    };
}

#endif