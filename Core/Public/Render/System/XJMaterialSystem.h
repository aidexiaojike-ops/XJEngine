#ifndef XJ_MATERIAL_SYSTEM_H
#define XJ_MATERIAL_SYSTEM_H

#include "Graphic/VulkanCommon.h"
#include "ECS/XJSystem.h"
#include "glm/glm.hpp"

namespace XJ
{
    class XJVulkanRenderPass;
    class XJRenderTarget;
    class XJRenderContext;
    class XJScene;
    class XJVulkanDevice;
    class XJEntity;  // 添加这行
    class XJCameraComponent;  // 添加这行
    using XJVulkanCommandBuffer = VkCommandBuffer;

    class XJMaterialSystem : public XJSystem
    {
        friend class XJRenderTarget;
        public:
            virtual void OnInit(XJVulkanRenderPass *renderPass) = 0;
            virtual void OnRender(XJVulkanCommandBuffer cmdBuffer, XJRenderTarget* renderTarget) = 0;
            virtual void OnDestroy() = 0;

        protected:
            // 编辑器选中轮廓和辅助图标仍需要查询实体，场景有效性由 RenderTarget 检查。
            XJScene* XJGetScene() const;
            XJVulkanDevice *XJGetDevice() const;
            const glm::mat4 XJGetProjMat(XJRenderTarget *renderTarget) const;
            const glm::mat4 XJGetViewMat(XJRenderTarget *renderTarget) const;

            XJRenderContext* mRenderContext = nullptr; // 由所属 RenderTarget 在 OnInit 前绑定。
            const XJRenderTarget* mRenderTarget = nullptr;

    };
}

#endif
