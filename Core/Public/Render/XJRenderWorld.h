#ifndef XJ_RENDER_WORLD_H
#define XJ_RENDER_WORLD_H

#include "Render/Material/XJMaterialRenderItem.h"
#include "Render/System/XJLightSystem.h"
#include "Render/XJLightUbo.h"
#include "Render/XJRenderViewOptions.h"

#include <glm/vec3.hpp>
#include <vector>

namespace XJ
{
    class XJEntity;
    class XJScene;

    // 每个渲染目标独立提取一次绘制数据，不保存场景、实体或组件指针。
    class XJRenderWorld
    {
        public:
            void Build(const XJScene* scene, XJEntity* camera, XJRenderViewMode mode);
            void Clear();

            const std::vector<XJMaterialRenderItem>& GetSurfaceItems() const { return mSurfaceItems; }
            const std::vector<XJMaterialRenderItem>& GetBaseItems() const { return mBaseItems; }
            const std::vector<XJRenderLight>& GetLights() const { return mLights; }
            const XJLightUbo& GetLightData() const { return mLightData; }

            bool HasValidCamera() const { return mHasValidCamera; }
            const glm::mat4& GetViewMatrix() const { return mViewMatrix; }
            const glm::mat4& GetProjectionMatrix() const { return mProjectionMatrix; }
            const glm::vec3& GetCameraPosition() const { return mCameraPosition; }

        private:
            std::vector<XJMaterialRenderItem> mSurfaceItems;
            std::vector<XJMaterialRenderItem> mBaseItems;
            std::vector<XJRenderLight> mLights;
            XJLightUbo mLightData{};
            glm::mat4 mViewMatrix{1.0f};
            glm::mat4 mProjectionMatrix{1.0f};
            glm::vec3 mCameraPosition{0.0f};
            bool mHasValidCamera = false;
    };
}

#endif
