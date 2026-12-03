#ifndef XJ_PHYSICS_LAYERS_H
#define XJ_PHYSICS_LAYERS_H

#include <array>
#include <cstdint>
#include <string>


namespace XJ
{
    using XJPhysicsLayerId = uint8_t;
    struct XJPhysicsLayers 
    {
        static constexpr unsigned Count = 32;
        std::array<std::string, Count> Names;
        std::array<uint32_t, Count> Rows{};

        XJPhysicsLayers() 
        {
            Rows.fill(UINT32_MAX);
            for (unsigned i = 0; i < Count; ++i) Names[i] = "Layer " + std::to_string(i);
            Names[0] = "World"; Names[1] = "Actors";
        }
        
        bool Allows(unsigned a, unsigned b) const 
        {
            return a < Count && b < Count && (Rows[a] & (uint32_t{1} << b)) != 0;
        }

        bool Set(unsigned a, unsigned b, bool enabled) 
        {
            if (a >= Count || b >= Count) return false;
            const auto setBit = [enabled](uint32_t& row, unsigned bit) 
            {
                const auto mask = uint32_t{1} << bit;
                if (enabled) row |= mask; else row &= ~mask;
            };
            setBit(Rows[a], b); setBit(Rows[b], a); return true;
        }
    };

}
#endif
