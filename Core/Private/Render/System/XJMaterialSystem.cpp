#include "Render/System/XJMaterialSystem.h"
#include "Render/XJRenderTarget.h"
#include "Render/XJRenderContext.h"

namespace XJ
{
    XJVulkanDevice* XJMaterialSystem::XJGetDevice() const
    {
        return mRenderContext ? mRenderContext->XJGetDevice() : nullptr;
    }

    XJScene* XJMaterialSystem::XJGetScene() const
    {
        return mRenderTarget ? mRenderTarget->XJGetScene() : nullptr;
    }

    const glm::mat4 XJMaterialSystem::XJGetProjMat(XJRenderTarget* renderTarget) const
    {
        return renderTarget ? renderTarget->XJGetRenderWorld().GetProjectionMatrix() : glm::mat4{1.0f};
    }

    const glm::mat4 XJMaterialSystem::XJGetViewMat(XJRenderTarget* renderTarget) const
    {
        return renderTarget ? renderTarget->XJGetRenderWorld().GetViewMatrix() : glm::mat4{1.0f};
    }
}
