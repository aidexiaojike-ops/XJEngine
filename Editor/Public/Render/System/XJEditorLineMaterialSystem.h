#pragma once

#include "Render/System/XJMaterialSystem.h"
#include <memory>
#include <optional>

namespace XJ
{
    class XJMesh;
    class XJVulkanPipeline;
    class XJVulkanPipelineLayout;

    class XJEditorLineMaterialSystem : public XJMaterialSystem
    {
    public:
        void OnInit(XJVulkanRenderPass* renderPass) override;
        void OnDestroy() override;
    protected:
        bool BeginLines(XJVulkanCommandBuffer cmd, XJRenderTarget* target, glm::mat4& viewProjection);
        void DrawLines(XJVulkanCommandBuffer cmd, XJRenderTarget* target, XJMesh* mesh,
                       const glm::mat4& mvp, const glm::vec4& color, std::optional<uint32_t> submesh = {});
    private:
        std::shared_ptr<XJVulkanPipelineLayout> mPipelineLayout;
        std::shared_ptr<XJVulkanPipeline> mPipeline;
    };
}
