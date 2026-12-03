#include "Services/XJPhysicsLayerSettingsService.h"
#include "Asset/Serialization/XJJsonIO.h"
#include "Physics/XJPhysicsLayerJson.h"
#include <fstream>
#include <spdlog/spdlog.h>

namespace XJ {
XJPhysicsLayers XJPhysicsLayerSettingsService::Load(const std::filesystem::path& root) {
    const auto path=root/"Config/PhysicsLayers.json";
    XJPhysicsLayers layers;
    std::ifstream in(path);
    if (in && in.peek()!=std::istream::traits_type::eof() &&
        !DecodeLayers(nlohmann::json::parse(in,nullptr,false),layers))
        spdlog::warn("Invalid physics layer configuration: {}",path.string());
    return layers;
}
bool XJPhysicsLayerSettingsService::Save(const std::filesystem::path& root,const XJPhysicsLayers& settings) {
    return WriteJsonFileAtomic(root/"Config/PhysicsLayers.json",EncodeLayers(settings));
}
}
