#include "Physics/XJPhysicsFactory.h"
#include "Physics/XJPhysicsWorld.h"

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>

#include <cmath>
#include <memory>
#include <utility>

#include <spdlog/spdlog.h>

namespace XJ
{
    namespace
    {
        bool IsFiniteVector(const glm::dvec3& value)//检查向量是否有限
        {
            return std::isfinite(value.x) &&
                   std::isfinite(value.y) &&
                   std::isfinite(value.z);
        }

        bool IsFiniteRotation(const glm::dquat& value)
        {
            if (!std::isfinite(value.w) ||
                !std::isfinite(value.x) ||
                !std::isfinite(value.y) ||
                !std::isfinite(value.z))
            {
                return false;
            }

            const double lengthSquared = glm::dot(value, value);

            return std::isfinite(lengthSquared) && std::abs(lengthSquared - 1.0) < 1.0e-4;
        }

        bool IsPositive(double value)
        {
            return std::isfinite(value) && value > 0.0;
        }

        bool IsNonNegative(double value)//检查是否非负
        {
            return std::isfinite(value) && value >= 0.0;
        }

        bool IsValidScale(const glm::dvec3& scale)
        {
            return IsFiniteVector(scale) &&
                   std::abs(scale.x) > 1.0e-8 &&
                   std::abs(scale.y) > 1.0e-8 &&
                   std::abs(scale.z) > 1.0e-8;
        }
    }

    XJPhysicsResult XJPhysicsFactory::CreateWorld(const XJPhysicsWorldConfig& config, std::unique_ptr<XJPhysicsWorld>& outWorld)
    {
        if(outWorld)
            return XJPhysicsResult::AlreadyInitialized;
        // 只在初始化成功后移交世界所有权。
        auto candidate = std::make_unique<XJPhysicsWorld>();
        const auto result = candidate->Initialize(config);

        if (result != XJPhysicsResult::Success)
        {
            spdlog::error(
                "Physics world creation failed, result={}",
                XJPhysicsResultToString(result));

            return result;
        }

        outWorld = std::move(candidate);
        return XJPhysicsResult::Success;
    }

    XJPhysicsResult XJPhysicsFactory::ValidateBody(const XJPhysicsBodyDesc& desc)
    {
        if (desc.Shapes.empty())
            return XJPhysicsResult::InvalidArgument;

        if (!IsFiniteVector(desc.Position) ||
            !IsFiniteRotation(desc.Rotation) ||
            !IsValidScale(desc.Scale))
        {
            return XJPhysicsResult::InvalidArgument;
        }

        switch (desc.MotionType)
        {
            case XJMotionType::Static:
            case XJMotionType::Kinematic:
            case XJMotionType::Dynamic:
                break;

            default:
                return XJPhysicsResult::InvalidArgument;
        }

        // 32 是当前项目中未指定 Layer 的标记。
        if (desc.LayerId > XJPhysicsLayers::Count)
            return XJPhysicsResult::InvalidArgument;

        if (desc.MotionType == XJMotionType::Dynamic && !IsPositive(desc.Mass))
            return XJPhysicsResult::InvalidArgument;

        if (!IsNonNegative(desc.Friction) ||
            !IsNonNegative(desc.Restitution) ||
            desc.Restitution > 1.0f ||
            !IsNonNegative(desc.LinearDamping) ||
            !IsNonNegative(desc.AngularDamping) ||
            !std::isfinite(desc.GravityFactor))
        {
            return XJPhysicsResult::InvalidArgument;
        }

        const bool allAxesLocked =
            desc.LockLinearX &&
            desc.LockLinearY &&
            desc.LockLinearZ &&
            desc.LockAngularX &&
            desc.LockAngularY &&
            desc.LockAngularZ;

        if (desc.MotionType != XJMotionType::Static && allAxesLocked)
            return XJPhysicsResult::InvalidArgument;

        for (const auto& shape : desc.Shapes)
        {
            if (!IsFiniteVector(shape.LocalPosition) || !IsFiniteRotation(shape.LocalRotation))
                return XJPhysicsResult::InvalidArgument;


            switch (shape.Type)
            {
                case XJColliderShapeType::Box:
                {
                    if (!IsPositive(shape.HalfExtent.x) ||
                        !IsPositive(shape.HalfExtent.y) ||
                        !IsPositive(shape.HalfExtent.z))
                    {
                        return XJPhysicsResult::InvalidArgument;
                    }

                    break;
                }

                case XJColliderShapeType::Sphere:
                {
                    if (!IsPositive(shape.Radius))
                        return XJPhysicsResult::InvalidArgument;

                    break;
                }

                case XJColliderShapeType::Capsule:
                {
                    if (!IsPositive(shape.Radius) ||
                        !IsPositive(shape.HalfHeight))
                    {
                        return XJPhysicsResult::InvalidArgument;
                    }

                    break;
                }

                case XJColliderShapeType::ConvexHull:
                {
                    if (shape.HullPoints.size() < 4)
                        return XJPhysicsResult::InvalidArgument;

                    break;
                }

                case XJColliderShapeType::TriangleMesh:
                {
                    if (desc.MotionType != XJMotionType::Static ||
                        shape.MeshVertices.empty() ||
                        shape.MeshIndices.empty() ||
                        shape.MeshIndices.size() % 3 != 0)
                    {
                        return XJPhysicsResult::InvalidArgument;
                    }

                    for (uint32_t index : shape.MeshIndices)
                    {
                        if (index >= shape.MeshVertices.size())
                            return XJPhysicsResult::InvalidArgument;
                    }

                    break;
                }

                case XJColliderShapeType::HeightField:
                {
                    const uint64_t count =
                        shape.HeightSampleCount;

                    if (desc.MotionType != XJMotionType::Static ||
                        count < 2 || ((count - 1) & (count - 2)) != 0 ||
                        !IsFiniteVector(shape.HeightScale) ||
                        shape.HeightScale.x <= 0 || shape.HeightScale.z <= 0 ||
                        count * count != shape.HeightSamples.size())
                    {
                        return XJPhysicsResult::InvalidArgument;
                    }

                    break;
                }

                default:
                    return XJPhysicsResult::InvalidArgument;
            }
        }

        return XJPhysicsResult::Success;
    }

    XJPhysicsResult XJPhysicsFactory::CreateBody(XJPhysicsWorld& world, const XJPhysicsBodyDesc& desc, XJPhysicsBodyId& outBodyId)
    {
        outBodyId = {};

        if (!world.IsInitialized())
            return XJPhysicsResult::NotInitialized;

        const auto result = ValidateBody(desc);

        if (result != XJPhysicsResult::Success)
            return result;

        return world.CreateBody(desc, outBodyId);
    }

    XJPhysicsResult XJPhysicsFactory::ValidateCharacter(const XJPhysicsCharacterDesc& desc)//验证角色
    {
        if (!IsFiniteVector(desc.Position))
            return XJPhysicsResult::InvalidArgument;

        if (!desc.Settings.Enabled || !desc.Settings.IsValid())
        {
            return XJPhysicsResult::InvalidArgument;
        }

        return XJPhysicsResult::Success;
    }

    XJPhysicsResult XJPhysicsFactory::CreateCharacter(XJPhysicsWorld& world, const XJPhysicsCharacterDesc& desc, XJPhysicsCharacterId& outCharacterId)
    {
        outCharacterId = 0;//初始化ID

        if(!world.IsInitialized())//世界是否初始化？
            return XJPhysicsResult::NotInitialized;

        const auto result = ValidateCharacter(desc);//验证角色

        if(result != XJPhysicsResult::Success)
            return result;

        const auto& settings = desc.Settings;

        return world.CreateCharacter(//创建角色
            desc.Position,
            settings.Radius,
            settings.HalfHeight,
            settings.MaxSlopeAngleDegrees,
            settings.StepHeight,
            settings.SnapToGroundDistance,
            outCharacterId);
    }


    XJPhysicsResult XJPhysicsFactory::ValidateJoint(const XJPhysicsResolvedJointDesc& desc)
    {
        if (!desc.BodyA.IsValid() ||
            !desc.BodyB.IsValid() ||
            desc.BodyA.Value == desc.BodyB.Value)
        {
            return XJPhysicsResult::InvalidArgument;
        }

        const auto& settings = desc.Settings;

        if (!IsFiniteVector(settings.WorldAnchorA) || !IsFiniteVector(settings.WorldAnchorB))
        {
            return XJPhysicsResult::InvalidArgument;
        }

        switch (settings.Type)
        {
            case XJPhysicsJointType::Fixed:
            case XJPhysicsJointType::Point:
                break;

            case XJPhysicsJointType::Distance:
            {
                const double min = settings.MinDistance;
                const double max = settings.MaxDistance;

                if (!std::isfinite(min) ||
                    !std::isfinite(max) ||
                    (min < 0.0 && min != -1.0) ||
                    (max < 0.0 && max != -1.0) ||
                    (min >= 0.0 && max >= 0.0 && min > max))
                {
                    return XJPhysicsResult::InvalidArgument;
                }

                break;
            }

            case XJPhysicsJointType::Hinge:
            {
                if (!IsFiniteVector(settings.HingeAxis) ||
                    !IsFiniteVector(settings.HingeNormal))
                {
                    return XJPhysicsResult::InvalidArgument;
                }

                const double axisLength =
                    glm::length(settings.HingeAxis);

                const double normalLength =
                    glm::length(settings.HingeNormal);

                if (!IsPositive(axisLength) ||
                    !IsPositive(normalLength))
                {
                    return XJPhysicsResult::InvalidArgument;
                }

                const auto axis = settings.HingeAxis / axisLength;

                const auto normal = settings.HingeNormal / normalLength;

                if (std::abs(glm::dot(axis, normal)) > 1.0e-4)
                    return XJPhysicsResult::InvalidArgument;

                const double min = settings.LimitMinRadians;
                const double max = settings.LimitMaxRadians;

                constexpr double pi = static_cast<double>(glm::pi<float>());

                if (!std::isfinite(min) ||
                    !std::isfinite(max) ||
                    min < -pi ||
                    max > pi ||
                    min > 0.0 ||
                    max < 0.0 ||
                    min >= max)
                {
                    return XJPhysicsResult::InvalidArgument;
                }

                break;
            }

            default:
                return XJPhysicsResult::InvalidArgument;
        }

        return XJPhysicsResult::Success;
    }

    XJPhysicsResult XJPhysicsFactory::CreateJoint(XJPhysicsWorld& world, const XJPhysicsResolvedJointDesc& desc, XJPhysicsJointId& outJointId)
    {
        outJointId = 0;

        if (!world.IsInitialized())
            return XJPhysicsResult::NotInitialized;

        const auto result = ValidateJoint(desc);

        if (result != XJPhysicsResult::Success)
            return result;

        const auto& settings = desc.Settings;

        return world.CreateJoint(
            settings.Type,
            desc.BodyA.Value,
            desc.BodyB.Value,
            settings.WorldAnchorA,
            settings.WorldAnchorB,
            settings.HingeAxis,
            settings.HingeNormal,
            settings.LimitMinRadians,
            settings.LimitMaxRadians,
            settings.MinDistance,
            settings.MaxDistance,
            outJointId);
    }

}
