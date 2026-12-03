#include "Script/Runtime/XJScriptHostNativeInvoker.h"

#include "ECS/Component/XJTransformComponent.h"
#include "Physics/XJPhysicsEntityTypes.h"
#include "Script/Runtime/XJScriptTimers.h"

#include <string>
#include <utility>

namespace XJ
{
    namespace
    {
        using NativeResult = XJScriptNativeInvokeResult;

        NativeResult HostFailure(const XJScriptHostStatus& status)//主机失败
        {
            return NativeResult::Failure(
                XJScriptNativeErrorCode::HostFailure,
                status.Message.empty()
                    ? "Script host operation failed"
                    : status.Message);
        }

        NativeResult Unavailable(std::string service)//不开用
        {
            return NativeResult::Failure(
                XJScriptNativeErrorCode::HostFailure,
                std::move(service) + " service is unavailable");
        }

        template<typename T> NativeResult Convert(const XJScriptHostResult<T>& result)//转化
        {
            if (!result.IsValid())
            {
                if (!result.Status.IsValid())
                    return HostFailure(result.Status);

                return NativeResult::Failure(
                    XJScriptNativeErrorCode::HostFailure,
                    "Host operation succeeded without a result");
            }

            return NativeResult::Success(XJScriptValue{*result.Value});
        }

        NativeResult Convert(const XJScriptHostStatus& status)//转化
        {
            return status.IsValid()
                ? NativeResult::Success()
                : HostFailure(status);
        }
    }

    XJScriptHostNativeInvoker::XJScriptHostNativeInvoker(XJScriptHostServices services)
        : mServices(std::move(services))
    {
    }

    std::shared_ptr<const XJScriptNativeCatalogue> XJScriptHostNativeInvoker::GetNativeCatalogue() const//获取原生目录
    {
        return XJGetInitialNativeCatalogue();
    }

    XJScriptNativeInvokeResult XJScriptHostNativeInvoker::InvokeTransform(//调试变化
        int operation,
        bool explicitEntity,
        std::span<const XJScriptValue> arguments,
        XJScriptNativeContext& context)
    {
        if(!mServices.Transforms)//先判断对象有没有tansform数据
            return Unavailable("Transform");
        //获取uuid
        const XJScriptEntityRef entity = explicitEntity ? std::get<XJScriptEntityRef>(arguments[0]) : context.Call.Owner;

        const bool write = operation % 2 != 0;
        const XJScriptSpace space = operation % 4>= 2 ? XJScriptSpace::World : XJScriptSpace::Local;//判断坐标空间

        XJScriptTransformProperty property;//存储获取对象的transform

        switch (operation / 4)
        {
            case 0:
                property = XJScriptTransformProperty::Position;
                break;

            case 1:
                property = XJScriptTransformProperty::EulerAngles;
                break;

            case 2:
                property = XJScriptTransformProperty::Scale;
                break;

            default:
                return NativeResult::Failure(
                    XJScriptNativeErrorCode::UnsupportedFunction,
                    "Unknown Transform operation");
        }

        if (!write)
        {
            return Convert(
                mServices.Transforms->Read(
                    entity, space, property));
        }

        const auto valueIndex = explicitEntity ? 1 : 0;
        const auto value =  std::get<XJScriptVec3>(arguments[valueIndex]);
        const auto status = mServices.Transforms->Write(entity, space, property, value);

        if(space == XJScriptSpace::Local)
            return Convert(status);

        // TrySet 只将“数学上无法应用”转换为 false。
        // 参数错误、失效实体、缺少组件仍然使调用失败。
        if(status.IsValid())
            return NativeResult::Success(true);

        if(status.Code == XJScriptHostError::NonInvertibleParent || status.Code == XJScriptHostError::NonFiniteResult)
        {
            return NativeResult::Success(false);
        }

        return HostFailure(status);
    }

    XJScriptNativeInvokeResult XJScriptHostNativeInvoker::Invoke(//调用
        XJScriptNativeFunctionId functionId,
        std::span<const XJScriptValue> arguments,
        XJScriptNativeContext& context)
    {
        const auto catalogue = GetNativeCatalogue();

        const auto* descriptor = catalogue ? catalogue->FindById(functionId) : nullptr;

        if (!descriptor)
        {
            return NativeResult::Failure(
                XJScriptNativeErrorCode::UnsupportedFunction,
                "Unknown native function ID");
        }

        if (arguments.size() != descriptor->ParameterTypes.size())
        {
            return NativeResult::Failure(
                XJScriptNativeErrorCode::InvalidArguments,
                "Native argument count mismatch");
        }

        for (size_t index = 0; index < arguments.size(); ++index)
        {
            if (XJGetScriptValueType(arguments[index]) !=
                    descriptor->ParameterTypes[index] ||
                !XJIsWellFormedScriptValue(arguments[index]))
            {
                return NativeResult::Failure(
                    XJScriptNativeErrorCode::InvalidArguments,
                    "Native argument type or value is invalid");
            }
        }

        const int id = static_cast<int>(functionId);

        if (id >= 200 && id < 224)
        {
            const int encoded = id - 200;

            return InvokeTransform(
                encoded / 2,
                encoded % 2 != 0,
                arguments,
                context);
        }

        using Id = XJScriptNativeFunctionId;

        switch (functionId)
        {
            case Id::InputLeftClicked:
                return mServices.Input ? NativeResult::Success(mServices.Input->WasLeftClicked(context.Call.Phase)) : Unavailable("Input");
            case Id::TimerDelay: case Id::TimerRepeat: case Id::TimerReady: case Id::TimerCancel:
                if (!context.Timers) return Unavailable("Timer");
                if (functionId == Id::TimerReady) return NativeResult::Success(context.Timers->Consume(std::get<int64_t>(arguments[0])));
                if (functionId == Id::TimerCancel) return NativeResult::Success(context.Timers->Cancel(std::get<int64_t>(arguments[0])));
                return NativeResult::Success(context.Timers->Start(std::get<double>(arguments[0]), functionId == Id::TimerRepeat));
            case Id::SceneSpawn: case Id::EntityAddComponent: case Id::MeshCopyFrom: case Id::ColliderSetBox: case Id::RigidBodySetMass:
            {
                auto* objects = mServices.Objects.get();
                if (!objects) return Unavailable("Scene objects");
                if (functionId == Id::SceneSpawn) return NativeResult::Success(objects->Spawn(std::get<std::string>(arguments[0]), std::get<XJScriptVec3>(arguments[1])));
                auto target = std::get<XJScriptEntityRef>(arguments[0]);
                if (functionId == Id::EntityAddComponent) return NativeResult::Success(objects->AddComponent(target, std::get<std::string>(arguments[1])));
                if (functionId == Id::MeshCopyFrom) return NativeResult::Success(objects->CopyRenderer(target, std::get<XJScriptEntityRef>(arguments[1])));
                if (functionId == Id::ColliderSetBox) return NativeResult::Success(objects->SetBox(target, std::get<XJScriptVec3>(arguments[1])));
                return NativeResult::Success(objects->SetMass(target, std::get<double>(arguments[1])));
            }
            case Id::TransformRotateY:
            {
                if (!mServices.Transforms)
                    return Unavailable("Transform");

                return Convert(mServices.Transforms->RotateLocalY(
                    context.Call.Owner, std::get<double>(arguments[0])));
            }

            case Id::SceneFindByUUID:
            {
                if (!mServices.Entities)
                    return Unavailable("Entity");

                return Convert(mServices.Entities->FindByUUID(std::get<std::string>(arguments[0])));
            }

            case Id::EntityIsValid:
            {
                if (!mServices.Entities)
                    return Unavailable("Entity");

                return NativeResult::Success(
                    mServices.Entities->IsValid(
                        std::get<XJScriptEntityRef>(
                            arguments[0])));
            }

            case Id::EntityGetUUID:
            {
                if (!mServices.Entities)
                    return Unavailable("Entity");

                return Convert(
                    mServices.Entities->GetUUID(
                        std::get<XJScriptEntityRef>(
                            arguments[0])));
            }

            case Id::EntitySelf:
            {
                if (!mServices.Entities)
                    return Unavailable("Entity");

                if (!mServices.Entities->IsValid(
                    context.Call.Owner))
                {
                    return NativeResult::Failure(
                        XJScriptNativeErrorCode::MissingEntity,
                        "Script owner is invalid");
                }

                return NativeResult::Success(
                    context.Call.Owner);
            }

            case Id::InputGetAxis:
            {
                if (!mServices.Input)
                    return Unavailable("Input");

                return Convert(
                    mServices.Input->GetAxis(
                        std::get<std::string>(
                            arguments[0])));
            }

            case Id::InputIsKeyHeld:
            {
                if (!mServices.Input)
                    return Unavailable("Input");

                return Convert(
                    mServices.Input->IsKeyHeld(
                        std::get<std::string>(
                            arguments[0])));
            }

            case Id::InputWasKeyPressed:
            {
                if (!mServices.Input)
                    return Unavailable("Input");

                return Convert(
                    mServices.Input->WasKeyPressed(
                        std::get<std::string>(
                            arguments[0]),
                        context.Call.Phase));
            }

            case Id::InputWasKeyReleased:
            {
                if (!mServices.Input)
                    return Unavailable("Input");

                return Convert(
                    mServices.Input->WasKeyReleased(
                        std::get<std::string>(
                            arguments[0]),
                        context.Call.Phase));
            }

            // ---------------- Physics ----------------
            case Id::PhysicsOverlapSphere:
            {
                if (!mServices.Physics)
                    return Unavailable("Physics");

                const uint32_t count = mServices.Physics->OverlapSphere(
                    std::get<XJScriptVec3>(arguments[0]),
                    std::get<double>(arguments[1]),
                    static_cast<uint32_t>(std::get<int64_t>(arguments[2])));

                return NativeResult::Success(static_cast<int64_t>(count));
            }


            case Id::PhysicsRaycast:
            {
                if (!mServices.Physics)
                    return Unavailable("Physics");

                const XJUUID hit = mServices.Physics->Raycast(
                    std::get<XJScriptVec3>(arguments[0]),
                    std::get<XJScriptVec3>(arguments[1]),
                    std::get<double>(arguments[2]),
                    static_cast<uint32_t>(std::get<int64_t>(arguments[3])));

                return MakeEntityRefResult(hit);
            }

     
            case Id::PhysicsOverlapEntityAt:
            {
                if (!mServices.Physics)
                    return Unavailable("Physics");

                const int64_t index = std::get<int64_t>(arguments[0]);
                if (index < 0)
                {
                    return NativeResult::Failure(
                        XJScriptNativeErrorCode::InvalidArguments,
                        "OverlapEntityAt index must be non-negative");
                }

                const XJUUID entity =
                    mServices.Physics->OverlapEntityAt(static_cast<uint32_t>(index));

                return MakeEntityRefResult(entity);
            }

            case Id::CharacterMove:
            {
                if (!mServices.Physics) return Unavailable("Physics");
                XJUUID owner{0};
                if (!ResolveEntityArgument(context.Call.Owner, owner))
                    return NativeResult::Failure(XJScriptNativeErrorCode::MissingEntity, "Invalid character owner");
                return NativeResult::Success(mServices.Physics->MoveCharacter(owner, std::get<XJScriptVec3>(arguments[0])));
            }

            case Id::PhysicsAddForce:
            case Id::PhysicsAddImpulse:
            case Id::PhysicsSetVelocity:
            {
                if (!mServices.Physics)
                    return Unavailable("Physics");

                XJUUID target{};
                if (!ResolveEntityArgument(arguments[0], target))
                {
                    return NativeResult::Failure(
                        XJScriptNativeErrorCode::MissingEntity,
                        "Entity reference is invalid or expired");
                }

                const auto& vector = std::get<XJScriptVec3>(arguments[1]);

                bool applied = false;
                if (functionId == Id::PhysicsAddForce)
                    applied = mServices.Physics->AddForce(target, vector);
                else if (functionId == Id::PhysicsAddImpulse)
                    applied = mServices.Physics->AddImpulse(target, vector);
                else
                    applied = mServices.Physics->SetLinearVelocity(target, vector);

                return NativeResult::Success(applied);
            }

            case Id::PhysicsTeleport:
            {
                if (!mServices.Physics)
                    return Unavailable("Physics");

                XJUUID target{};
                if (!ResolveEntityArgument(arguments[0], target))
                {
                    return NativeResult::Failure(
                        XJScriptNativeErrorCode::MissingEntity,
                        "Entity reference is invalid or expired");
                }

                const bool applied = mServices.Physics->Teleport(
                    target,
                    std::get<XJScriptVec3>(arguments[1]),
                    std::get<XJScriptVec3>(arguments[2]));

                return NativeResult::Success(applied);
            }

            case Id::PhysicsContactEventCount:
            {
                if (!mServices.Physics)
                    return Unavailable("Physics");

                return NativeResult::Success(
                    static_cast<int64_t>(mServices.Physics->ContactEventCount()));
            }

            case Id::PhysicsContactEventAt:
            {
                if (!mServices.Physics)
                    return Unavailable("Physics");

                const int64_t index = std::get<int64_t>(arguments[0]);
                if (index < 0)
                {
                    return NativeResult::Failure(
                        XJScriptNativeErrorCode::InvalidArguments,
                        "ContactEventAt index must be non-negative");
                }

                XJPhysicsContactEvent event;
                if (!mServices.Physics->ContactEventAt(
                        static_cast<uint32_t>(index), event))
                {
                    return NativeResult::Failure(
                        XJScriptNativeErrorCode::InvalidArguments,
                        "Contact event index is out of range");
                }

                // 返回对方实体（EntityA 为调用方时返回 EntityB，反之亦然）。
                // 脚本最常问的是"我和谁撞了"。
                XJUUID owner{0};
                if (!ResolveEntityArgument(context.Call.Owner, owner) ||
                    (event.EntityA != owner && event.EntityB != owner))
                    return NativeResult::Failure(XJScriptNativeErrorCode::InvalidArguments,
                        "Contact event does not belong to caller");

                const XJUUID other =
                    (owner != 0 && event.EntityA == owner) ? event.EntityB : event.EntityA;

                return MakeEntityRefResult(other);
            }

            case Id::LogInfo:
            case Id::LogWarn:
            case Id::LogError:
            {
                if (!mServices.Log)
                    return Unavailable("Log");

                XJScriptLogLevel level =
                    XJScriptLogLevel::Info;

                if (functionId == Id::LogWarn)
                    level = XJScriptLogLevel::Warning;
                else if (functionId == Id::LogError)
                    level = XJScriptLogLevel::Error;

                return Convert(
                    mServices.Log->Write(
                        context.Call,
                        level,
                        std::get<std::string>(
                            arguments[0])));
            }

            default:
                break;
        }

        // Vec3Create 由现有 XJScriptValueNativeInvoker 处理，
        // VM 执行时已经自动套上该适配器。
        return NativeResult::Failure(
            XJScriptNativeErrorCode::UnsupportedFunction,
            "Native function is not handled by the host dispatcher");
    }

    bool XJScriptHostNativeInvoker::ResolveEntityArgument(
        const XJScriptValue& value, XJUUID& outEntity) const
    {
        outEntity = XJUUID(0);

        if (!mServices.Entities)
            return false;

        const auto& reference = std::get<XJScriptEntityRef>(value);
        if (reference.IsNull())
            return false;

        // 通过实体服务解析：它会校验 ScopeId 和 Generation，
        // 并且能感知实体是否已被销毁。
        const auto uuidText = mServices.Entities->GetUUID(reference);
        if (!uuidText.IsValid() || !uuidText.Value.has_value())
            return false;

        try
        {
            const uint64_t raw = std::stoull(*uuidText.Value);
            if (raw == 0)
                return false;

            outEntity = XJUUID(raw);
            return true;
        }
        catch (const std::exception&)
        {
            return false;
        }
    }

    XJScriptNativeInvokeResult XJScriptHostNativeInvoker::MakeEntityRefResult(
        XJUUID entity) const
    {
        if (entity == XJUUID(0) || !mServices.Entities)
            return NativeResult::Success(XJScriptEntityRef{});

        const auto found = mServices.Entities->FindByUUID(
            std::to_string(static_cast<uint64_t>(entity)));

        if (!found.IsValid() || !found.Value.has_value())
            return NativeResult::Success(XJScriptEntityRef{});

        return NativeResult::Success(*found.Value);
    }
    
}
