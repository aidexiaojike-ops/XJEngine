#ifndef XJ_SCRIPT_HOST_SERVICES_H
#define XJ_SCRIPT_HOST_SERVICES_H

#include "Script/Value/XJScriptValue.h"
#include "ECS/XJUUID.h"
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace XJ
{
    // 前向声明：接触事件由物理模块定义。
    // 脚本宿主头不引入 Physics 头，避免 glm/EnTT 依赖扩散到脚本测试。
    struct XJPhysicsContactEvent;

    enum class XJScriptSpace {Local, World};//空间
    enum class XJScriptPhase { Create, Update, FixedUpdate, Destroy };//阶段
    enum class XJScriptLogLevel { Info, Warning, Error };//log等级
    enum class XJScriptTransformProperty { Position, EulerAngles, Scale };//transform
   
    enum class XJScriptHostError //报错符号
    {
        None, InvalidArgument, InvalidUUID, MissingEntity,
        MissingTransform, NonInvertibleParent, NonFiniteResult,
        ServiceUnavailable
    };

    struct XJScriptHostStatus//主机状态
    {
        XJScriptHostError Code = XJScriptHostError::None;
        std::string Message;
        bool IsValid() const { return Code == XJScriptHostError::None; }
    };

    template<typename T> struct XJScriptHostResult//主机结果
    {   
        std::optional<T> Value;
        XJScriptHostStatus Status;
        bool IsValid() const { return Status.IsValid() && Value.has_value(); }
    };

    struct XJScriptCallContext//联系上下文
    {
        XJScriptEntityRef Owner;
        uint64_t SlotId = 0;
        uint64_t FrameId = 0;
        XJScriptPhase Phase = XJScriptPhase::Create;
    };

    class IXJScriptEntityService//脚本控制ECS
    {
        public:
            virtual ~IXJScriptEntityService() = default;
            virtual XJScriptHostResult<XJScriptEntityRef> FindByUUID(std::string_view uuid) = 0;
            virtual bool IsValid(XJScriptEntityRef entity) const = 0;
            virtual XJScriptHostResult<std::string> GetUUID(XJScriptEntityRef entity) const = 0;
    };

    class IXJScriptTransformService//脚本控制Transform
    {
        public:
            virtual ~IXJScriptTransformService() = default;
            virtual XJScriptHostResult<XJScriptVec3> Read(XJScriptEntityRef entity, XJScriptSpace space, XJScriptTransformProperty property) = 0;
            virtual XJScriptHostStatus Write(XJScriptEntityRef entity, XJScriptSpace space, XJScriptTransformProperty property, XJScriptVec3 value) = 0;
            virtual XJScriptHostStatus RotateLocalY(XJScriptEntityRef entity, double deltaDegrees) = 0;
    };

    class IXJScriptObjectService {
    public:
        virtual ~IXJScriptObjectService() = default;
        virtual XJScriptEntityRef Spawn(std::string_view, XJScriptVec3) = 0;
        virtual bool AddComponent(XJScriptEntityRef, std::string_view) = 0;
        virtual bool CopyRenderer(XJScriptEntityRef target, XJScriptEntityRef source) = 0;
        virtual bool SetBox(XJScriptEntityRef, XJScriptVec3) = 0;
        virtual bool SetMass(XJScriptEntityRef, double) = 0;
    };

    // 脚本侧的物理门面。
    // 约束：只出现 XJUUID，不出现任何 Jolt 类型。
    class IXJScriptPhysicsService
    {
        public:
            virtual ~IXJScriptPhysicsService() = default;

            // 射线检测。返回命中的实体 UUID；未命中返回 0。
            // 参数非法时返回 0 并记录一次 warn。
            virtual XJUUID Raycast(XJScriptVec3 origin, XJScriptVec3 direction,
                double maxDistance, uint32_t layerMask) = 0;

            // 球形重叠。返回数量，结果缓存供 OverlapEntityAt 读取。
            virtual uint32_t OverlapSphere(XJScriptVec3 center, double radius,
                uint32_t layerMask) = 0;

            // 读取上一次 OverlapSphere 结果的第 index 个实体。越界返回 0。
            virtual XJUUID OverlapEntityAt(uint32_t index) = 0;

            // ---- 命令 ----
            virtual bool AddForce(XJUUID entity, XJScriptVec3 force) = 0;
            virtual bool AddImpulse(XJUUID entity, XJScriptVec3 impulse) = 0;
            // rotation 为角度制欧拉角，和脚本侧的 Transform API 一致。
            virtual bool Teleport(XJUUID entity, XJScriptVec3 position,
                XJScriptVec3 rotationEulerDegrees) = 0;
            virtual bool SetLinearVelocity(XJUUID entity, XJScriptVec3 velocity) = 0;
            virtual bool MoveCharacter(XJUUID owner, XJScriptVec3 velocity) = 0;

            // ---- 接触事件收件箱（PostPhysics 阶段写入，脚本下次 FixedUpdate 读取）----
            virtual void PushContactEvent(const XJPhysicsContactEvent& event) = 0;
            virtual uint32_t ContactEventCount() const = 0;
            virtual bool ContactEventAt(uint32_t index, XJPhysicsContactEvent& outEvent) const = 0;
            virtual void ClearContactEvents() = 0;

            // ---- 调用者标识 ----
            // 每次 native 调用前由 Invoker 设置，用于隔离"最后一次查询结果"。
            // 不设置时所有脚本共享同一份缓存，脚本 A 的结果会被脚本 B 覆盖。
            virtual void SetCurrentCaller(XJUUID owner, XJUUID slotId) = 0;
            virtual void MarkBodyDirty(XJUUID) {}
    };

    class IXJScriptInputService//脚本 输入
    {
        public:
            virtual ~IXJScriptInputService() = default;
            virtual bool WasLeftClicked(XJScriptPhase) const { return false; }
            virtual XJScriptHostResult<double> GetAxis(std::string_view axis) const = 0;
            virtual XJScriptHostResult<bool> IsKeyHeld(std::string_view key) const = 0;
            virtual XJScriptHostResult<bool> WasKeyPressed(std::string_view key, XJScriptPhase phase) const = 0;
            virtual XJScriptHostResult<bool> WasKeyReleased(std::string_view key, XJScriptPhase phase) const = 0;
    };

    class IXJScriptLogService//脚本log
    {
        public:
            virtual ~IXJScriptLogService() = default;
            virtual XJScriptHostStatus Write(const XJScriptCallContext& context, XJScriptLogLevel level, std::string_view message) = 0;
    };

    struct XJScriptHostServices//状态
    {
        std::shared_ptr<IXJScriptEntityService> Entities;
        std::shared_ptr<IXJScriptTransformService> Transforms;
        std::shared_ptr<IXJScriptInputService> Input;
        std::shared_ptr<IXJScriptLogService> Log;
        std::shared_ptr<IXJScriptPhysicsService> Physics;   // 可选，为空表示该场景没有物理
        std::shared_ptr<IXJScriptObjectService> Objects;
    };
}

#endif
