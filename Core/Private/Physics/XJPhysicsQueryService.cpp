#include "Physics/XJPhysicsQueryService.h"
#include "Physics/XJPhysicsWorld.h"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cmath>

namespace XJ
{ 

    namespace
    {
        // 把 glm::dvec3 安全转成 Jolt 能表示的 float 分量。
        // 超出 float 范围时返回 false —— 静默截断会让查询打向完全错误的位置。
        bool IsRepresentableAsJoltFloat(double value)
        {
            constexpr double kFloatMax = 3.402823466e+38;
            return std::isfinite(value) && std::abs(value) <= kFloatMax;
        }
    }

    XJPhysicsQueryService::XJPhysicsQueryService(const XJPhysicsWorld& world,
        BodyIdResolver resolver)
        : mWorld(world), mResolver(std::move(resolver))
    {
    }

    bool XJPhysicsQueryService::ValidateVector(const glm::dvec3& value, const char* name) const
    {
        if (std::isfinite(value.x) && std::isfinite(value.y) &&
            std::isfinite(value.z) &&
            IsRepresentableAsJoltFloat(value.x) &&
            IsRepresentableAsJoltFloat(value.y) &&
            IsRepresentableAsJoltFloat(value.z))
        {
            return true;
        }

        spdlog::warn("Physics query rejected non-finite or unrepresentable {}", name);
        return false;
    }
    
    bool XJPhysicsQueryService::ValidatePositive(double value, const char* name) const
    {
        if (value > 0.0 && IsRepresentableAsJoltFloat(value) && static_cast<float>(value) > 0.0f)
            return true;

        spdlog::warn("Physics query rejected invalid {}={}", name, value);
        return false;
    }

    bool XJPhysicsQueryService::ValidateMask(uint32_t layerMask) const
    {
        if (layerMask != 0)
            return true;

        spdlog::warn("Physics query rejected zero layer mask");
        return false;
    }

    bool XJPhysicsQueryService::NormalizeDirection(const glm::dvec3& direction, glm::dvec3& outUnit)
    {
        const double maxComponent = std::max(std::abs(direction.x), std::max(std::abs(direction.y),std::abs(direction.z)));

        if (!std::isfinite(maxComponent) || maxComponent <= 0.0)
            return false;

         // 先缩放再求模，避免 dot(v, v) 溢出或下溢。
         const glm::dvec3 scaled = direction / maxComponent;
         const double length = std::sqrt(glm::dot(scaled, scaled));

         if (!std::isfinite(length) || length <= 0.0)
            return false;

        outUnit = scaled / length;
        return true;
    }

    XJPhysicsResult XJPhysicsQueryService::Raycast(const glm::dvec3& origin,
        const glm::dvec3& direction, double maxDistance, uint32_t layerMask,
        std::optional<XJPhysicsHit>& outHit) const
    {
        outHit.reset();

        if (!ValidateVector(origin, "ray origin") ||
            !ValidateVector(direction, "ray direction") ||
            !ValidatePositive(maxDistance, "ray distance") ||
            !ValidateMask(layerMask))
        {
            return XJPhysicsResult::InvalidArgument;
        }

        glm::dvec3 unit{0.0};

        if (!NormalizeDirection(direction, unit) || glm::vec3(unit * maxDistance) == glm::vec3(0.0f))
        {
            spdlog::warn("Physics query rejected zero ray displacement");
            return XJPhysicsResult::InvalidArgument;
        }

        XJPhysicsRawHit raw;
        if (!mWorld.CastRayRaw(origin, unit, maxDistance, layerMask, raw))
            return XJPhysicsResult::Success;   // 合法查询，未命中

        XJUUID entity{ 0 };
        if (!mResolver(raw.BodyIdValue, entity) || entity == XJUUID(0))
            return XJPhysicsResult::Success;   // Body 已失效，视为未命中

        outHit = XJPhysicsHit{ entity, raw.Point, raw.Normal, raw.Distance };
        return XJPhysicsResult::Success;
    }


    XJPhysicsResult XJPhysicsQueryService::ShapeCast(const glm::dvec3& center,
        double radius, const glm::dvec3& direction, double maxDistance,
        uint32_t layerMask, std::optional<XJPhysicsHit>& outHit) const
    {
        outHit.reset();

        if (!ValidateVector(center, "shape cast center") ||
            !ValidateVector(direction, "shape cast direction") ||
            !ValidatePositive(radius, "shape cast radius") ||
            !ValidatePositive(maxDistance, "shape cast distance") ||
            !ValidateMask(layerMask))
        {
            return XJPhysicsResult::InvalidArgument;
        }

        glm::dvec3 unit{ 0.0 };
        if (!NormalizeDirection(direction, unit) || glm::vec3(unit * maxDistance) == glm::vec3(0.0f))
        {
            spdlog::warn("Physics query rejected zero shape cast displacement");
            return XJPhysicsResult::InvalidArgument;
        }

        XJPhysicsRawHit raw;
        if (!mWorld.CastSphereRaw(center, radius, unit, maxDistance, layerMask, raw))
            return XJPhysicsResult::Success;

        XJUUID entity{ 0 };
        if (!mResolver(raw.BodyIdValue, entity) || entity == XJUUID(0))
            return XJPhysicsResult::Success;

        outHit = XJPhysicsHit{ entity, raw.Point, raw.Normal, raw.Distance };
        return XJPhysicsResult::Success;
    }

    XJPhysicsResult XJPhysicsQueryService::OverlapSphere(const glm::dvec3& center,
        double radius, uint32_t layerMask, std::vector<XJUUID>& outEntities) const
    {
        outEntities.clear();

        if (!ValidateVector(center, "overlap center") ||
            !ValidatePositive(radius, "overlap radius") ||
            !ValidateMask(layerMask))
        {
            return XJPhysicsResult::InvalidArgument;
        }

        std::vector<uint32_t> rawBodyIds;
        mWorld.OverlapSphereRaw(center, radius, layerMask, rawBodyIds);

        outEntities.reserve(rawBodyIds.size());
        for (uint32_t rawBodyId : rawBodyIds)
        {
            XJUUID entity{ 0 };
            if (mResolver(rawBodyId, entity) && entity != XJUUID(0))
                outEntities.push_back(entity);
        }

        // 复合碰撞体的多个子形状会重复命中同一实体，必须去重；
        // 排序让调用方拿到稳定顺序，便于测试和确定性逻辑。
        std::sort(outEntities.begin(), outEntities.end(),
            [](XJUUID a, XJUUID b)
            {
                return static_cast<uint64_t>(a) < static_cast<uint64_t>(b);
            });

        outEntities.erase(std::unique(outEntities.begin(), outEntities.end()),
            outEntities.end());

        return XJPhysicsResult::Success;
    }

}
