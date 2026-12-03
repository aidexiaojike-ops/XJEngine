#pragma once
#include "Physics/XJPhysicsLayers.h"
#include <nlohmann/json.hpp>
namespace XJ {
    inline nlohmann::json EncodeLayers(const XJPhysicsLayers& p)
    {
        return {{"version", 1}, {"names", p.Names}, {"rows", p.Rows}};
    }

    inline bool DecodeLayers(const nlohmann::json& j, XJPhysicsLayers& result)
    {
        if (!j.is_object() || !j.contains("version") || j.at("version") != 1 ||
            !j.contains("names") || !j.contains("rows")) return false;
        
        const auto& names = j.at("names"); const auto& rows = j.at("rows");
        
        if (!names.is_array() || !rows.is_array() || names.size()!=32 || rows.size()!=32) return false;

        XJPhysicsLayers tmp;
        
        for (unsigned i=0; i<32; ++i) 
        {
            if (!names[i].is_string() || !rows[i].is_number_unsigned()) return false;
            const auto n = rows[i].get<uint64_t>();
            if (n > UINT32_MAX) return false;
            tmp.Names[i] = names[i].get<std::string>();
            if (tmp.Names[i].empty()) return false;
            tmp.Rows[i] = static_cast<uint32_t>(n);
        }
        for (unsigned a=0;a<32;++a) for (unsigned b=0;b<a;++b)
            if (tmp.Allows(a,b) != tmp.Allows(b,a)) return false;
        
            result = std::move(tmp); return true;
    }
}
