#ifndef XJ_RENDER_RESOURCE_STATS_H
#define XJ_RENDER_RESOURCE_STATS_H

#include <cstdint>
#include <cstddef>

namespace XJ
{
    struct XJResourceCacheStats
    {
        // 包含失效 weak_ptr 的缓存条目数量。
        size_t EntryCount = 0;

        // 当前仍然存活的资源数量。
        size_t LiveCount = 0;
        uint64_t HitCount = 0;
        uint64_t MissCount = 0;
        uint64_t CreateCount = 0;


        double GetHitRate() const
        {
            const uint64_t total = HitCount + MissCount;

            if (total == 0)
                return 0.0;

            return static_cast<double>(HitCount) /
                   static_cast<double>(total);
        }
    };


    struct XJRenderResourceStats
    {
        XJResourceCacheStats Mesh;
        XJResourceCacheStats Texture;
        XJResourceCacheStats Sampler;
        size_t MaterialInstanceCount = 0;
    };
}

#endif