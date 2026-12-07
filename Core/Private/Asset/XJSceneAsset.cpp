#include "Asset/XJSceneAsset.h"
#include <unordered_set>
#include <spdlog/spdlog.h>

namespace XJ
{
    XJSceneEntityData* XJSceneAsset::FindEntity(XJUUID id)
    {
        for(auto& e: Entities)
           if (e.UUID == id) return &e;
        return nullptr;
    }
    const XJSceneEntityData* XJSceneAsset::FindEntity(XJUUID id) const
    {
        for (const auto& e : Entities)
            if (e.UUID == id) return &e;
        return nullptr;
    }

    bool XJSceneAsset::ValidateJoints() const 
    {
        std::unordered_set<XJUUID> entities, components;
        for (const auto& e : Entities) entities.insert(e.UUID);
        
        for (const auto& e : Entities) 
        {
            if (!e.Joint) continue;
            const auto& d = *e.Joint;
            const auto& s = d.Settings;
            const char* why = s.Error();
            if (!why && (d.UUID == 0 || !components.insert(d.UUID).second)) why = "zero or duplicate component UUID";
            if (!why && s.OtherEntity != 0 && s.OtherEntity == e.UUID) why = "self reference";
            if (!why && s.OtherEntity != 0 && !entities.contains(s.OtherEntity)) why = "target entity missing";
            if (why) 
            {
                spdlog::error("Joint on '{}' A={} B={}: {}", e.Name, static_cast<uint64_t>(e.UUID),
                              static_cast<uint64_t>(s.OtherEntity), why);
                return false;
            }
        }
        return true;
    }
}