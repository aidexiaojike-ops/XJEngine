#include "Render/System/XJMaterialSystem.h"
#include "Render/XJRenderTarget.h"
#include "Render/XJRenderContext.h"
#include "ECS/Component/XJCameraComponent.h"
#include "ECS/XJEntity.h"

namespace XJ
{
    XJVulkanDevice* XJMaterialSystem::XJGetDevice() const
    {
        return mRenderContext ? mRenderContext->XJGetDevice() : nullptr;
    }

    const glm::mat4 XJMaterialSystem::XJGetProjMat(XJRenderTarget *renderTarget) const
    {
        glm::mat4 projMat{1.f};

        if(!renderTarget)
            return projMat;

        XJEntity *kCamera = renderTarget->XJGetCamera();
        if(XJEntity::HasComponent<XJCameraComponent>(kCamera))
        {
            auto &kCameraComp = kCamera->GetComponent<XJCameraComponent>();
            if (!kCameraComp.XJGetEnabled())
                return projMat;

            projMat = kCameraComp.XJGetProjectionMatrix();
        }
        return projMat;

    }
    const glm::mat4 XJMaterialSystem::XJGetViewMat(XJRenderTarget *renderTarget) const
    {
        glm::mat4 viewMat{1.f};

        if (!renderTarget)
            return viewMat;
        XJEntity *kCamera = renderTarget->XJGetCamera();
        if(XJEntity::HasComponent<XJCameraComponent>(kCamera))
        {
            auto &kCameraComp = kCamera->GetComponent<XJCameraComponent>();
            if (!kCameraComp.XJGetEnabled())
                return viewMat;

            viewMat = kCameraComp.XJGetViewMatrix();
        }
        return viewMat;

    }
}

