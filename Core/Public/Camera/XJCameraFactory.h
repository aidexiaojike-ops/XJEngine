#ifndef XJ_CAMERA_FACTORY_H
#define XJ_CAMERA_FACTORY_H

#include "ECS/XJUUID.h"
#include <string>

namespace XJ
{
    class XJEntity;
    class XJScene;
    struct XJSceneCameraData;

    class XJCameraFactory final
    {
        private:
            static constexpr float DefaultFov = 60.0f;

        public:
            XJCameraFactory() = delete;

            // 创建独立相机实体。预览相机由调用方指定保留的 UUID 和视野。
            [[nodiscard]]
            static XJEntity* Create(XJScene& scene, const std::string& name,
                                    const XJUUID& uuid = XJUUID{}, float fov = DefaultFov);

            // 给已有实体添加相机，保留原来的 Transform。
            [[nodiscard]]
            static bool AddCamera(XJEntity& entity, float fov = DefaultFov);

            // 恢复存档时由场景决定组件组成，不额外创建 Transform。
            [[nodiscard]]
            static bool RestoreCamera(XJEntity& entity, const XJSceneCameraData& data);
    };
}

#endif
