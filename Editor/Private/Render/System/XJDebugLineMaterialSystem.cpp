#include "Render/System/XJDebugLineMaterialSystem.h"
#include "Render/XJRenderTarget.h"
#include "Graphic/XJGPUResourceFactory.h"
#include "Graphic/XJVulkanBuffer.h"
#include "Graphic/XJVulkanFrameBuffer.h"
#include "Graphic/XJVulkanPipeline.h"

namespace XJ {
void XJDebugLineMaterialSystem::OnInit(XJVulkanRenderPass* pass) {
    auto* device = XJGetDevice();
    if (!device || !pass) return;
    ShaderLayout layout;
    layout.pushConstantRanges = {{VK_SHADER_STAGE_VERTEX_BIT,0,sizeof(glm::mat4)}};
    mLayout = std::make_shared<XJVulkanPipelineLayout>(device,"Resource/Shader/EditorDebugLine.vert",
        "Resource/Shader/EditorLightGizmo.frag",layout);
    mPipeline = std::make_shared<XJVulkanPipeline>(device,pass,mLayout.get());
    std::vector<VkVertexInputBindingDescription> bindings={{0,sizeof(Vertex),VK_VERTEX_INPUT_RATE_VERTEX}};
    std::vector<VkVertexInputAttributeDescription> attributes={{0,0,VK_FORMAT_R32G32B32_SFLOAT,offsetof(Vertex,Position)},
        {1,0,VK_FORMAT_R8G8B8A8_UNORM,offsetof(Vertex,Color)}};
    mPipeline->SetVertexInputState(bindings,attributes);
    mPipeline->SetInputAssemblyState(VK_PRIMITIVE_TOPOLOGY_LINE_LIST);
    mPipeline->SetDynamicState({VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR});
    mPipeline->SetMultisampleState(VK_SAMPLE_COUNT_1_BIT,VK_FALSE);
    PipelineDepthStencilState depth;
    depth.depthTestEnable=VK_TRUE; depth.depthWriteEnable=VK_FALSE; depth.depthCompareOp=VK_COMPARE_OP_LESS_OR_EQUAL;
    mPipeline->SetDepthStencilState(depth);
    if (!mPipeline->Create() && !mPipeline->IsValid())
        mPipeline.reset();
}

void XJDebugLineMaterialSystem::OnRender(XJVulkanCommandBuffer cmd,XJRenderTarget* target) {
    if (!mFrame || mFrame->Lines.empty() || !target || !mPipeline || !mPipeline->IsValid()) return;
    auto* fb=target->XJGetCurrentFrameBuffer();
    if (!fb) return;
    const auto view=XJGetViewMat(target);
    const glm::dvec3 origin(glm::inverse(glm::dmat4(view))[3]);
    const auto vp=XJGetProjMat(target)*glm::mat4(glm::mat3(view));
    mVertices.clear();
    for (const auto& l:mFrame->Lines) {
        mVertices.push_back({glm::vec3(l.A-origin),l.Color});
        mVertices.push_back({glm::vec3(l.B-origin),l.Color});
    }
    // A command buffer is not recorded again until its submission has completed.
    auto& buffer=mBuffers[cmd];
    if (!buffer)
        buffer = XJGPUResourceFactory::CreateDynamicVertexBuffer(
            XJGetDevice(), XJPhysicsDebugFrame::MaxLines * 2 * sizeof(Vertex));
    if (buffer->WriteDataOffset(mVertices.data(),0,mVertices.size()*sizeof(Vertex))!=VK_SUCCESS) return;
    mPipeline->BindPipeline(cmd);
    VkViewport viewport{0,0,float(fb->XJGetWidth()),float(fb->XJGetHeight()),0,1};
    VkRect2D scissor{{0,0},{fb->XJGetWidth(),fb->XJGetHeight()}};
    vkCmdSetViewport(cmd,0,1,&viewport); vkCmdSetScissor(cmd,0,1,&scissor);
    vkCmdPushConstants(cmd,mLayout->XJGetPipelineLayout(),VK_SHADER_STAGE_VERTEX_BIT,0,sizeof(vp),&vp);
    VkDeviceSize offset=0; auto handle=buffer->XJGetBuffer();
    vkCmdBindVertexBuffers(cmd,0,1,&handle,&offset);
    vkCmdDraw(cmd,static_cast<uint32_t>(mVertices.size()),1,0,0); target->RecordDrawCall();
}
void XJDebugLineMaterialSystem::OnDestroy() {
    mBuffers.clear(); mPipeline.reset(); mLayout.reset();
}
}
