#ifndef XJ_ENTITY_FACTORY_H
#define XJ_ENTITY_FACTORY_H

#include "ECS/XJUUID.h"

#include <string>

namespace XJ
{
    class XJScene;
    class XJEntity;

    /**
     * 实体工厂
     *
     * 负责统一实体的创建方式以及基础组件初始化。
     *
     * 工厂不持有实体。
     * 实体的生命周期始终由 XJScene 管理。
     */
    class XJEntityFactory final
    {
        public:

            // 工厂只有静态方法，无需创建实例。
            XJEntityFactory() = delete;

            // 创建一个空实体。
            // 自动生成 UUID，不添加 Transform。
            static XJEntity* Create(XJScene& scene, const std::string& name = "");

            // 使用指定 UUID 创建空实体。
            // 主要用于场景反序列化。
            static XJEntity* CreateWithUUID(XJScene& scene, const XJUUID& uuid, const std::string& name = "");

            // 创建带 Transform 的实体。
            // 自动生成 UUID。
            static XJEntity* CreateWithTransform(XJScene& scene, const std::string& name = "");

            // 使用指定 UUID 创建带 Transform 的实体。
            static XJEntity* CreateWithUUIDAndTransform(XJScene& scene, const XJUUID& uuid, const std::string& name = "");
    };

}
#endif