#ifndef XJ_PHYSICS_CREATION_TYPES_H
#define XJ_PHYSICS_CREATION_TYPES_H

#include "Physics/XJPhysicsTypes.h"
#include "Physics/XJPhysicsEntityTypes.h"
#include "Physics/XJCharacterSettings.h"

#include <cstdint>
#include <string>

namespace XJ
{
    using XJPhysicsCharacterId = uint32_t;
    using XJPhysicsJointId = uint32_t;

    // 角色创建描述
    struct XJPhysicsCharacterDesc
    {
        glm::dvec3 Position{ 0.0 };

        XJCharacterSettings Settings;
    };

    // UUID 已经解析为当前物理世界中的 BodyId
    struct XJPhysicsResolvedJointDesc
    {
        XJPhysicsBodyId BodyA;
        XJPhysicsBodyId BodyB;

        XJPhysicsJointDesc Settings;
    };

    // ECS 转换物理描述时的结果
    enum class XJPhysicsBuildStatus : uint8_t
    {
        Success = 0,

        Skipped,
        Disabled,

        MissingCollider,
        MissingTransform,
        MissingDependency,

        InvalidEntity,
        InvalidShape,
        InvalidTransform,
        InvalidConfiguration,

        ComponentConflict
    };

    struct XJPhysicsBuildResult
    {
        XJPhysicsBuildStatus Status = XJPhysicsBuildStatus::Skipped;

        std::string Message;
        [[nodiscard]]
        bool IsSuccess() const
        {
            return Status == XJPhysicsBuildStatus::Success;
        }

        [[nodiscard]]
        bool IsSkipped() const
        {
            return Status == XJPhysicsBuildStatus::Skipped || Status == XJPhysicsBuildStatus::Disabled;
        }

        static XJPhysicsBuildResult Success()//ECS 组件转换及配置检查
        {
            return {XJPhysicsBuildStatus::Success,{}};
        }
    };


}

#endif