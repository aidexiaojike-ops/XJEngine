#include "Physics/XJPhysicsDescBuilder.h"

#include "Render/Resource/XJMesh.h"

#include "ECS/XJEntity.h"
#include "ECS/Component/XJColliderComponent.h"
#include "ECS/Component/XJRigidBodyComponent.h"
#include "ECS/Component/XJTransformComponent.h"
#include "ECS/Component/XJCharacterControllerComponent.h"
#include "ECS/Component/XJPhysicsJointComponent.h"
#include "ECS/Component/Material/XJSurfaceMaterialComponent.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <string>
#include <utility>

namespace XJ
{
    namespace
    {
        // 从实体的 XJSurfaceMaterialComponent 取渲染网格顶点，
        // 填充 desc 的 MeshVertices/MeshIndices 或 HullPoints。
        //
        // 关键：绝不把渲染网格直接用于 Dynamic。
        // Jolt 的 MeshShape 没有体积和惯性，动态物体会穿透、抖动、爆炸。
        // 有动态需求时自动降级为 ConvexHull（凸包近似）。
        bool FillShapeFromRenderMesh( XJEntity& entity, const XJColliderShape& shape,
            XJPhysicsShapeDesc& outDesc, bool useConvexHull, std::string& outError)
        {
            if (!entity.HasComponent<XJSurfaceMaterialComponent>())
            {
                outError =
                    "Render mesh collider requires a mesh renderer.";

                return false;
            }

            const auto& renderer = entity.GetComponent<XJSurfaceMaterialComponent>();

            if (renderer.XJGetMaterialCount() == 0)
            {
                outError = "Mesh renderer contains no mesh.";
                return false;
            }

            const XJMesh* mesh = renderer.XJGetMesh(0);

            if (!mesh)
            {
                outError = "Render mesh is null.";
                return false;
            }

            const auto& positions = mesh->GetCpuPositions();
            const auto& indices = mesh->GetCpuIndices();

            if (positions.empty())
            {
                outError = "Render mesh contains no CPU positions.";
                return false;
            }

            if (useConvexHull || shape.Type == XJColliderShapeType::ConvexHull)
            {
                outDesc.Type = XJColliderShapeType::ConvexHull;

                outDesc.HullPoints.clear();
                outDesc.HullPoints.reserve(positions.size());

                for (const auto& position : positions)
                {
                    outDesc.HullPoints.emplace_back(position);
                }

                return true;
            }

            if (indices.empty())
            {
                outError = "Render mesh contains no CPU indices.";
                return false;
            }

            outDesc.Type = XJColliderShapeType::TriangleMesh;

            outDesc.MeshVertices.clear();
            outDesc.MeshVertices.reserve(positions.size());

            for (const auto& position : positions)
            {
                outDesc.MeshVertices.emplace_back(position);
            }

            outDesc.MeshIndices = indices;

            return true;
        }

    }

    XJPhysicsBuildResult XJPhysicsDescBuilder::BuildBody(XJEntity& entity, XJPhysicsBodyDesc& outDesc)
    {
        using Status = XJPhysicsBuildStatus;
        outDesc = {};

        if (!entity.IsValid())
            return {Status::InvalidEntity, "Invalid entity."};

        if (entity.HasComponent<XJCharacterControllerComponent>())
            return {Status::Skipped, {}};

        const bool hasCollider = entity.HasComponent<XJColliderComponent>();
        const bool hasRigidBody = entity.HasComponent<XJRigidBodyComponent>();

        if(!hasCollider)
        {
            if(hasRigidBody)
            {
                return {Status::MissingCollider, "RigidBody requires Collider."};
            }

            return {Status::Skipped, {}};
        }

        const auto& collider = entity.GetComponent<XJColliderComponent>();

        if (hasRigidBody)
        {
            const auto& body = entity.GetComponent<XJRigidBodyComponent>();

            if (!body.Enabled)
                return {Status::Disabled, {}};

            outDesc.MotionType = body.MotionType;

            outDesc.Mass = body.Mass;

            outDesc.Friction = body.Friction;
            outDesc.Restitution = body.Restitution;

            outDesc.LinearDamping = body.LinearDamping;
            outDesc.AngularDamping = body.AngularDamping;

            outDesc.GravityFactor = body.GravityFactor;

            outDesc.AllowSleep = body.AllowSleep;

            outDesc.ContinuousCollision =
                body.ContinuousCollision;

            outDesc.LockLinearX = body.LockLinearX;
            outDesc.LockLinearY = body.LockLinearY;
            outDesc.LockLinearZ = body.LockLinearZ;

            outDesc.LockAngularX = body.LockAngularX;
            outDesc.LockAngularY = body.LockAngularY;
            outDesc.LockAngularZ = body.LockAngularZ;
        }
        else
        {
            outDesc.MotionType = XJMotionType::Static;
        }


        if (collider.Shapes.empty())
        {
            return {Status::InvalidShape, "Collider has no shapes."};
        }

        if (!collider.HasConsistentSensorFlag())
        {
            return {Status::InvalidConfiguration, "Collider mixes sensor and non-sensor shapes."};
        }
        outDesc.LayerId = collider.LayerId;
        outDesc.IsSensor = collider.IsSensor();

        if (entity.HasComponent<XJTransformComponent>())
        {
            const auto& transform = entity.GetComponent<XJTransformComponent>();

            if (transform.ReadWorldPosition(outDesc.Position)
                    != XJTransformStatus::Success ||
                transform.ReadWorldRotation(outDesc.Rotation)
                    != XJTransformStatus::Success ||
                transform.ReadLossyWorldScale(outDesc.Scale)
                    != XJTransformStatus::Success)
            {
                return {Status::InvalidTransform, "Cannot evaluate body world transform."};
            }
        }

        outDesc.Shapes.reserve(collider.Shapes.size());

        for (const auto& shape : collider.Shapes)
        {
            XJPhysicsShapeDesc desc;

            desc.Type = shape.Type;

            desc.LocalPosition =
                glm::dvec3(shape.LocalPosition);

            desc.LocalRotation =
                XJTransformComponent::RotationFromEulerXYZ(
                    glm::dvec3(shape.LocalEulerDegrees));

            desc.HalfExtent = glm::dvec3(shape.Size);

            desc.Radius = shape.Radius;

            desc.HalfHeight = shape.HalfHeight;

            if (shape.bUseRenderMesh)
            {
                std::string error;

                const bool useConvexHull =
                    outDesc.MotionType != XJMotionType::Static;

                if (!FillShapeFromRenderMesh(
                        entity,
                        shape,
                        desc,
                        useConvexHull,
                        error))
                {
                    return {
                        Status::InvalidShape,
                        std::move(error)
                    };
                }
            }

            outDesc.Shapes.push_back(std::move(desc));
        }

        return XJPhysicsBuildResult::Success();

    }

    XJPhysicsBuildResult XJPhysicsDescBuilder::BuildCharacter(XJEntity& entity, XJPhysicsCharacterDesc& outDesc)
    {
        using Status = XJPhysicsBuildStatus;

        outDesc = {};

        if (!entity.IsValid())
            return {Status::InvalidEntity, "Invalid entity."};

        if (!entity.HasComponent<XJCharacterControllerComponent>())
            return {Status::Skipped, {}};

        const auto& character =
            entity.GetComponent<XJCharacterControllerComponent>();

        if (!character.Enabled)
            return {Status::Disabled, {}};

        if (entity.HasComponent<XJRigidBodyComponent>())
        {
            return {Status::ComponentConflict, "CharacterController and RigidBody are mutually exclusive."};
        }

        if (!character.IsValid())
        {
            return {Status::InvalidConfiguration, "Invalid character controller settings."};
        }

        outDesc.Settings = static_cast<const XJCharacterSettings&>(character);

        if (entity.HasComponent<XJTransformComponent>())
        {
            const auto& transform = entity.GetComponent<XJTransformComponent>();

            if (transform.ReadWorldPosition(outDesc.Position)
                != XJTransformStatus::Success)
            {
                return {Status::InvalidTransform, "Cannot evaluate character position."};
            }
        }

        return XJPhysicsBuildResult::Success();
    }
    XJPhysicsBuildResult XJPhysicsDescBuilder::BuildJoint(XJEntity& entityA, XJEntity& entityB, XJPhysicsJointDesc& outDesc)
    {
        using Status = XJPhysicsBuildStatus;

        outDesc = {};

        if (!entityA.IsValid() || !entityB.IsValid())
            return {Status::InvalidEntity, "Invalid joint entity."};

        if (entityA == entityB)
        {
            return {Status::InvalidConfiguration, "Joint cannot target its owner."};
        }

        if (!entityA.HasComponent<XJPhysicsJointComponent>())
            return {Status::Skipped, {}};

        const auto& component =
            entityA.GetComponent<XJPhysicsJointComponent>();

        const auto& settings = component.Settings;

        if (!settings.Enabled)
            return {Status::Disabled, {}};

        if (settings.OtherEntity != entityB.XJGetUUID())
            return {Status::MissingDependency, "Joint target does not match."};


        if (const char* error = settings.Error())
            return {Status::InvalidConfiguration, error};


        if (!entityA.HasComponent<XJTransformComponent>() ||
            !entityB.HasComponent<XJTransformComponent>())
        {
            return {Status::MissingTransform, "Both joint entities require Transform."};
        }

        XJTransformWorldState worldA;
        XJTransformWorldState worldB;

        if (entityA.GetComponent<XJTransformComponent>()
                .EvaluateWorld(worldA) != XJTransformStatus::Success ||
            entityB.GetComponent<XJTransformComponent>()
                .EvaluateWorld(worldB) != XJTransformStatus::Success)
        {
            return {
                Status::InvalidTransform,
                "Cannot evaluate joint transforms."
            };
        }

        outDesc.Type = settings.Type;

        outDesc.EntityA = entityA.XJGetUUID();
        outDesc.EntityB = entityB.XJGetUUID();

        outDesc.WorldAnchorA = glm::dvec3(worldA.Matrix * glm::dvec4(settings.LocalAnchorA, 1.0));

        outDesc.WorldAnchorB = glm::dvec3(worldB.Matrix * glm::dvec4(settings.LocalAnchorB, 1.0));

        if (settings.Type == XJPhysicsJointType::Hinge)
        {
            const glm::dvec3 axis = glm::normalize( worldA.Rotation * glm::dvec3(settings.LocalAxisA));
            const glm::dvec3 reference = worldA.Rotation * glm::dvec3(settings.LocalNormalA);

            outDesc.HingeAxis = axis;

            outDesc.HingeNormal = glm::normalize( reference - axis * glm::dot(axis, reference));
        }

        outDesc.LimitMinRadians = settings.LimitMinRadians;
        outDesc.LimitMaxRadians = settings.LimitMaxRadians;

        outDesc.MinDistance = settings.MinDistance;
        outDesc.MaxDistance = settings.MaxDistance;

        return XJPhysicsBuildResult::Success();
    }
}
