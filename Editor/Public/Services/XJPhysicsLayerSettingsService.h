#pragma once
#include <filesystem>
#include "Physics/XJPhysicsLayers.h"

namespace XJ {
class XJPhysicsLayerSettingsService {
public:
    static XJPhysicsLayers Load(const std::filesystem::path& resourceRoot);
    static bool Save(const std::filesystem::path& resourceRoot, const XJPhysicsLayers& settings);
};
}
