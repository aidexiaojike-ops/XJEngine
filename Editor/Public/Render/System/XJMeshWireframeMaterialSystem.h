#pragma once

#include "Render/System/XJEditorLineMaterialSystem.h"
#include <map>

namespace XJ
{
    class XJMeshWireframeMaterialSystem final : public XJEditorLineMaterialSystem
    {
    public:
        void OnRender(XJVulkanCommandBuffer cmd, XJRenderTarget* target) override;
        void OnDestroy() override;
    private:
        XJMesh* WireMesh(const std::shared_ptr<XJMesh>& source);
        std::map<std::weak_ptr<XJMesh>, std::shared_ptr<XJMesh>, std::owner_less<>> mWireMeshes;
    };
}
