#include "Camera/XJCameraFactory.h"

#include "Asset/XJSceneAsset.h"
#include "ECS/Component/XJCameraComponent.h"
#include "ECS/Component/XJTransformComponent.h"
#include "ECS/XJEntity.h"
#include "ECS/XJEntityFactory.h"
#include "ECS/XJScene.h"

namespace XJ
{
    namespace
    {
        // 先设置 Near，Far 的下限由当前 Near 决定。
        XJCameraComponent& AttachCamera(XJEntity& entity, float fov, float nearClip, float farClip)
        {
            auto& camera = entity.AddComponent<XJCameraComponent>();
            camera.XJSetFov(fov);
            camera.XJSetNear(nearClip);
            camera.XJSetFar(farClip);
            return camera;
        }
    }

    XJEntity* XJCameraFactory::Create(
        XJScene& scene, const std::string& name, const XJUUID& uuid, float fov)
    {
        auto* entity = XJEntityFactory::CreateWithUUIDAndTransform(scene, uuid, name);
        if (!entity)
            return nullptr;

        try
        {
            auto& transform = entity->GetComponent<XJTransformComponent>();
            if (transform.SetLocalPosition({0.0, 1.5, 3.0}) == XJTransformStatus::Success &&
                AddCamera(*entity, fov))
                return entity;
        }
        catch (...)
        {
            scene.DestroyEntity(entity);
            throw;
        }

        scene.DestroyEntity(entity);
        return nullptr;
    }

    bool XJCameraFactory::AddCamera(XJEntity& entity, float fov)
    {
        if (!entity.IsValid() || entity.HasComponent<XJCameraComponent>())
            return false;

        const bool addTransform = !entity.HasComponent<XJTransformComponent>();
        if (addTransform)
            entity.AddComponent<XJTransformComponent>();

        try
        {
            AttachCamera(entity, fov, 0.1f, 100.0f);
            return true;
        }
        catch (...)
        {
            if (addTransform)
                entity.RemoveComponent<XJTransformComponent>();
            throw;
        }
    }

    bool XJCameraFactory::RestoreCamera(XJEntity& entity, const XJSceneCameraData& data)
    {
        if (!entity.IsValid() || entity.HasComponent<XJCameraComponent>())
            return false;

        auto& camera = AttachCamera(entity, data.Fov, data.NearClip, data.FarClip);
        if (data.UUID != 0)
            camera.XJSetUUID(data.UUID);

        camera.XJSetEnabled(data.Enabled);
        camera.XJSetCameraMode(data.Orbit ? CameraMode::Orbit : CameraMode::Free);
        camera.XJSetTarget(data.Target);
        camera.XJSetRadius(data.Radius);
        return true;
    }
}
