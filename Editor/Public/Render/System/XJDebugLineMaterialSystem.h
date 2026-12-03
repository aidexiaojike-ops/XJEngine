#pragma once
#include "Render/System/XJMaterialSystem.h"
#include "Physics/XJPhysicsDiagnostics.h"
#include <memory>
#include <unordered_map>

namespace XJ {
class XJVulkanBuffer;
class XJVulkanPipeline;
class XJVulkanPipelineLayout;

// Non-owning, read-only input; the host owns the frame for the pass lifetime.
class XJDebugLineMaterialSystem final : public XJMaterialSystem {
public:
    explicit XJDebugLineMaterialSystem(const XJPhysicsDebugFrame* lines) : mFrame(lines) {}
    void OnInit(XJVulkanRenderPass* pass) override;
    void OnRender(XJVulkanCommandBuffer cmd, XJRenderTarget* target) override;
    void OnDestroy() override;
private:
    struct Vertex { glm::vec3 Position; glm::u8vec4 Color; };
    const XJPhysicsDebugFrame* mFrame;
    std::vector<Vertex> mVertices;
    std::shared_ptr<XJVulkanPipelineLayout> mLayout;
    std::shared_ptr<XJVulkanPipeline> mPipeline;
    std::unordered_map<XJVulkanCommandBuffer,std::shared_ptr<XJVulkanBuffer>> mBuffers;
};
}
