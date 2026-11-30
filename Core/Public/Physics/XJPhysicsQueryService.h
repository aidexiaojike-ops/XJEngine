#ifndef XJ_PHYSICS_QUERY_SERVICE_H
#define XJ_PHYSICS_QUERY_SERVICE_H

#include "Physics/XJPhysicsTypes.h"
#include "Physics/XJPhysicsEntityTypes.h"

#include <functional>
#include <optional>
#include <vector>

namespace XJ
{
    class XJPhysicsWorld;
    // 给游戏逻辑 / 脚本用的查询门面。
    //
    // 职责划分：
    //   XJPhysicsWorld        -> 调 Jolt，返回原始 BodyID + 几何
    //   XJPhysicsQueryService -> 参数校验、层掩码、BodyID->UUID、去重排序
    //
    // 返回值语义：
    //   Success + outHit 为空  = 参数合法，但没打中
    //   其他结果
    class XJPhysicsQueryService
    {
        public:
            // 把原始 BodyID 解析成实体 UUID。返回 false 表示该 Body 已被销毁
            // 或无法映射（例如待删除实体），调用方应跳过它。
            using BodyIdResolver = std::function<bool(uint32_t bodyIdValue, XJUUID& outEntity)>;

            XJPhysicsQueryService(const XJPhysicsWorld& world, BodyIdResolver resolver);

            // 射线检测。direction 不需要预先归一化。
            XJPhysicsResult Raycast(const glm::dvec3& origin, const glm::dvec3& direction,
                double maxDistance, uint32_t layerMask,
                std::optional<XJPhysicsHit>& outHit) const;

            // 球形扫掠（不是任意凸体扫掠）。
            XJPhysicsResult ShapeCast(const glm::dvec3& center, double radius,
                const glm::dvec3& direction, double maxDistance, uint32_t layerMask,
                std::optional<XJPhysicsHit>& outHit) const;

            // 球形重叠。结果按 UUID 升序去重。
            XJPhysicsResult OverlapSphere(const glm::dvec3& center, double radius,
                uint32_t layerMask, std::vector<XJUUID>& outEntities) const;
        private:
             // 三个入口共用的输入校验。非法时记录一次 warn 并返回 false。
            bool ValidateVector(const glm::dvec3& value, const char* name) const;
            bool ValidatePositive(double value, const char* name) const;
            bool ValidateMask(uint32_t layerMask) const;

            // 方向归一化：先除以最大绝对分量，避免 dot(v,v) 对极大值溢出、
            // 对极小值下溢成 0。
            static bool NormalizeDirection(const glm::dvec3& direction,
                glm::dvec3& outUnit);

            const XJPhysicsWorld& mWorld;
            BodyIdResolver mResolver;
    };
}

#endif
