#include "ECS/XJEntityFactory.h"

#include "ECS/XJScene.h"
#include "ECS/XJEntity.h"
#include "ECS/Component/XJTransformComponent.h"

#include <spdlog/spdlog.h>
#include <exception>

namespace XJ
{
    // 创建一个普通空实体。
    XJEntity* XJEntityFactory::Create(XJScene& scene, const std::string& name)
    {
        // XJUUID 默认构造函数会自动生成 UUID。
        return CreateWithUUID(
            scene,
            XJUUID{},
            name);
    }


    // 创建指定 UUID 的空实体。
    XJEntity* XJEntityFactory::CreateWithUUID(XJScene& scene, const XJUUID& uuid, const std::string& name)
    {
        // 由 Scene 负责底层实体注册。
        return scene.CreateEntityInternal(
            uuid,
            name);
    }


    // 创建带 Transform 的实体。
    XJEntity* XJEntityFactory::CreateWithTransform(XJScene& scene, const std::string& name)
    {
        return CreateWithUUIDAndTransform(
            scene,
            XJUUID{},
            name);
    }


    // 创建指定 UUID 且带 Transform 的实体。
    XJEntity* XJEntityFactory::CreateWithUUIDAndTransform(
        XJScene& scene,
        const XJUUID& uuid,
        const std::string& name)
    {
        // 第一步，创建基础实体。
        XJEntity* entity = CreateWithUUID(
            scene,
            uuid,
            name);

        if (!entity)
            return nullptr;

        try
        {
            // 第二步，添加默认 Transform。
            //
            // 使用组件原有的默认构造值，
            // 保持当前引擎的初始化行为。
            entity->AddComponent<XJTransformComponent>();

            return entity;
        }
        catch (const std::exception& e)
        {
            // Transform 初始化失败时，
            // 通过 Scene 清理已创建的实体。
            scene.DestroyEntity(entity);

            spdlog::error(
                "Create entity '{}' failed: {}",
                name,
                e.what());

            return nullptr;
        }
        catch (...)
        {
            scene.DestroyEntity(entity);
            throw;
        }
    }
}