#ifndef XJ_PHYSICS_WORLD_H
#define XJ_PHYSICS_WORLD_H

#include "Physics/XJPhysicsTypes.h"
#include "Physics/XJPhysicsDiagnostics.h"


#include <glm/vec3.hpp>
#include <glm/gtc/quaternion.hpp>

#include <memory>

namespace XJ
{
    // 一个 Play 会话对应一个物理世界。
    //
    // 所有 Jolt 类型都在 .cpp 的 Impl 里，这个头文件不出现任何 Jolt 声明。
    // 因为 Core 以 PRIVATE 链接 Jolt，Editor 和可执行程序拿不到 Jolt 的
    // include 路径，只有保持公开头干净它们才能正常编译。
    class XJPhysicsWorld
    {
        public:
            XJPhysicsWorld();
            ~XJPhysicsWorld();

            XJPhysicsWorld(const XJPhysicsWorld&) = delete;
            XJPhysicsWorld& operator=(const XJPhysicsWorld&) = delete;
            XJPhysicsWorld(XJPhysicsWorld&&) noexcept;
            XJPhysicsWorld& operator=(XJPhysicsWorld&&) noexcept;

            XJPhysicsResult Initialize(const XJPhysicsWorldConfig& config = {});
            void Shutdown();
            bool IsInitialized() const;
            // ---- 形状创建 ----
            // 无限平面。pointOnPlane 是平面上一点，normal 需为单位向量。
            // 平面负半空间是实体（Jolt 约定），所以地面用 normal=(0,1,0) +
            // point=(0,0,0) 即可。
            XJPhysicsResult CreateStaticPlane(const glm::dvec3& normal, const glm::dvec3& pointOnPlane, XJPhysicsBodyId& outBodyId);

            XJPhysicsResult CreateStaticBox(const glm::dvec3& halfExtent,
                const glm::dvec3& position, const glm::dquat& rotation,
                XJPhysicsBodyId& outBodyId);

            XJPhysicsResult CreateDynamicBox(const glm::dvec3& halfExtent,
                const glm::dvec3& position, const glm::dquat& rotation,
                double mass, XJPhysicsBodyId& outBodyId);

            XJPhysicsResult CreateDynamicSphere(double radius,
                const glm::dvec3& position, const glm::dquat& rotation,
                double mass, XJPhysicsBodyId& outBodyId);

            bool DestroyBody(XJPhysicsBodyId bodyId);
            // 通用创建入口：支持多形状、摩擦、传感器、轴向锁、CCD 等。
            // 盒体和球体的便捷接口也通过这里创建。
            XJPhysicsResult CreateBody(const XJPhysicsBodyDesc& desc, XJPhysicsBodyId& outBodyId);

            // 直接设置刚体位姿（Teleport 语义）。
            // activate=false 时不会唤醒睡眠中的刚体。
            bool SetBodyPose(XJPhysicsBodyId bodyId,
                const glm::dvec3& position, const glm::dquat& rotation,
                bool activate = true);

            bool SetLinearVelocity(XJPhysicsBodyId bodyId, const glm::dvec3& velocity);

            // ---- 底层查询（返回原始 BodyID，由 XJPhysicsQueryService 二次处理）----
            // 返回 false 表示"未命中"；参数非法由上层拦截，不在这里报错。
            bool CastRayRaw(const glm::dvec3& origin, const glm::dvec3& direction,
                double maxDistance, uint32_t layerMask, XJPhysicsRawHit& outHit) const;

            // 球形扫掠（不是任意凸体扫掠）。
            bool CastSphereRaw(const glm::dvec3& center, double radius,
                const glm::dvec3& direction, double maxDistance,
                uint32_t layerMask, XJPhysicsRawHit& outHit) const;

            // 球形重叠，返回所有命中的原始 BodyID（可能有重复，去重交给上层）。
            void OverlapSphereRaw(const glm::dvec3& center, double radius,
                uint32_t layerMask, std::vector<uint32_t>& outBodyIds) const;


            // ---- 步进 ----
            XJPhysicsResult Step(double deltaTime);
            uint32_t GetActiveBodyCount() const;
            void CollectDebugLines(const glm::dvec3& eye, XJPhysicsDebugFrame& frame);

            // ---- 状态读取 ----
            bool GetBodyPose(XJPhysicsBodyId bodyId, glm::dvec3& outPosition, glm::dquat& outRotation) const;
            bool GetLinearVelocity(XJPhysicsBodyId bodyId, glm::dvec3& outVelocity) const;
            bool IsBodyActive(XJPhysicsBodyId bodyId) const;
            bool GetBodyMotionState(XJPhysicsBodyId bodyId, XJPhysicsBodyMotionState& outState) const;//读取刚体运动状态
            bool SetBodyMotionState(XJPhysicsBodyId bodyId, const XJPhysicsBodyMotionState& state);//设置刚体运动状态

            // 当前存活刚体数量，供测试与统计使用。
            uint32_t GetBodyCount() const;

            // 取出上一步收集的原始接触（主线程调用）。
            void TakeRawContacts(std::vector<XJPhysicsRawContact>& outContacts);

              
            bool AddForce(XJPhysicsBodyId bodyId, const glm::dvec3& force);
            bool AddImpulse(XJPhysicsBodyId bodyId, const glm::dvec3& impulse);


            // ---- 角色控制器 ----
            // 角色句柄，和 XJPhysicsBodyId 一样是不透明值。
            // 0 表示无效。
            using XJCharacterId = uint32_t;

            XJPhysicsResult CreateCharacter(const glm::dvec3& position,
                double radius, double halfHeight, double maxSlopeDegrees,
                double stepHeight, double snapToGroundDistance,
                XJCharacterId& outId);

            bool DestroyCharacter(XJCharacterId characterId);

            // 每固定步调用一次：提交期望速度并推进角色。
            bool UpdateCharacter(XJCharacterId characterId,
                const glm::dvec3& desiredVelocity, double gravityFactor,
                double deltaTime);

            bool GetCharacterPose(XJCharacterId characterId,
                glm::dvec3& outPosition, glm::dquat& outRotation) const;

            bool IsCharacterGrounded(XJCharacterId characterId) const;

            using XJJointId = uint32_t;

            // 创建关节。两个实体必须都已经有 Body。
           // 关节创建。bodyAValue / bodyBValue 是 XJPhysicsBodyId::Value
            // （已包含序列号的 32 位打包值）。
            // UUID 到 BodyID 的解析由当前世界的 XJPhysicsManager 完成。
            XJPhysicsResult CreateJoint(XJPhysicsJointType type,
                uint32_t bodyAValue, uint32_t bodyBValue,
                const glm::dvec3& worldAnchorA, const glm::dvec3& worldAnchorB,
                const glm::dvec3& hingeAxis, const glm::dvec3& hingeNormal,
                double limitMinRadians, double limitMaxRadians,
                double minDistance, double maxDistance,
                XJJointId& outId);

            bool DestroyJoint(XJJointId jointId);
            bool SetJointEnabled(XJJointId jointId, bool enabled);

        private:
            class Impl;
            std::unique_ptr<Impl> mImpl;


    };
}

#endif
