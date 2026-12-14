#include "Render/System/XJEditorLineMaterialSystem.h"
#include "Graphic/XJVulkanFrameBuffer.h"
#include "Graphic/XJVulkanPipeline.h"
#include "Graphic/XJVulkanVertex.h"
#include "Render/Resource/XJMesh.h"
#include "Render/XJRenderTarget.h"

namespace XJ
{
    namespace
    {
        struct GizmoPushConstants
        {
            glm::mat4 Mvp{1.0f};
            glm::vec4 Color{1.0f};
        };

        static_assert(sizeof(GizmoPushConstants) == 80);

    }

    void XJEditorLineMaterialSystem::OnInit(XJVulkanRenderPass* renderPass)
    {
        XJVulkanDevice* device = XJGetDevice();
        if (!device || !renderPass)
            return;

        const VkPushConstantRange pushConstantRange{
            .stageFlags = VK_SHADER_STAGE_VERTEX_BIT,
            .offset = 0,
            .size = sizeof(GizmoPushConstants)
        };
        ShaderLayout shaderLayout;
        shaderLayout.pushConstantRanges = {pushConstantRange};

        mPipelineLayout = std::make_shared<XJVulkanPipelineLayout>(
            device,
            "Resource/Shader/EditorLightGizmo.vert",
            "Resource/Shader/EditorLightGizmo.frag",
            shaderLayout);

        std::vector<VkVertexInputBindingDescription> bindings = {{
            .binding = 0,
            .stride = sizeof(XJVulkanVertex),
            .inputRate = VK_VERTEX_INPUT_RATE_VERTEX
        }};
        std::vector<VkVertexInputAttributeDescription> attributes = {{
            .location = 0,
            .binding = 0,
            .format = VK_FORMAT_R32G32B32_SFLOAT,
            .offset = offsetof(XJVulkanVertex, position)
        }};

        mPipeline = std::make_shared<XJVulkanPipeline>(device, renderPass, mPipelineLayout.get());
        mPipeline->SetVertexInputState(bindings, attributes);
        mPipeline->SetInputAssemblyState(VK_PRIMITIVE_TOPOLOGY_LINE_LIST);
        mPipeline->SetDynamicState({VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR});
        mPipeline->SetMultisampleState(VK_SAMPLE_COUNT_1_BIT, VK_FALSE);
        PipelineDepthStencilState depthState;
        depthState.depthTestEnable = VK_TRUE;
        depthState.depthWriteEnable = VK_FALSE;
        depthState.depthCompareOp = VK_COMPARE_OP_LESS;
        mPipeline->SetDepthStencilState(depthState);
        if (!mPipeline->Create() && !mPipeline->IsValid())
            mPipeline.reset();
    }

    bool XJEditorLineMaterialSystem::BeginLines(XJVulkanCommandBuffer cmdBuffer, XJRenderTarget* renderTarget, glm::mat4& viewProjection)
    {
        if (!renderTarget || !mPipeline || !mPipeline->IsValid() || !mPipelineLayout) return false;
        XJVulkanFrameBuffer* frameBuffer = renderTarget->XJGetCurrentFrameBuffer();
        if (!frameBuffer)
            return false;

        mPipeline->BindPipeline(cmdBuffer);

        VkViewport viewport{};
        viewport.width = static_cast<float>(frameBuffer->XJGetWidth());
        viewport.height = static_cast<float>(frameBuffer->XJGetHeight());
        viewport.maxDepth = 1.0f;
        vkCmdSetViewport(cmdBuffer, 0, 1, &viewport);

        VkRect2D scissor{};
        scissor.extent = {frameBuffer->XJGetWidth(), frameBuffer->XJGetHeight()};
        vkCmdSetScissor(cmdBuffer, 0, 1, &scissor);

        viewProjection = XJGetProjMat(renderTarget) * XJGetViewMat(renderTarget);
        return true;
    }

    void XJEditorLineMaterialSystem::DrawLines(XJVulkanCommandBuffer cmdBuffer, XJRenderTarget* renderTarget, XJMesh* mesh,
                                                const glm::mat4& mvp, const glm::vec4& color, std::optional<uint32_t> submesh)
    {
        if (!mesh || !mesh->IsValid())
            return;

        const GizmoPushConstants pushConstants{mvp, color};
        vkCmdPushConstants(
            cmdBuffer,
            mPipelineLayout->XJGetPipelineLayout(),
            VK_SHADER_STAGE_VERTEX_BIT,
            0,
            sizeof(pushConstants),
            &pushConstants);
        if (submesh ? mesh->DrawSubmesh(cmdBuffer, *submesh) : mesh->Draw(cmdBuffer))
            renderTarget->RecordDrawCall();
    }

    void XJEditorLineMaterialSystem::OnDestroy()
    {
        mPipeline.reset();
        mPipelineLayout.reset();
    }
}
