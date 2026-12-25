#include "Render/System/XJMeshWireframeMaterialSystem.h"
#include "ECS/Component/Material/XJBaseMaterialComponent.h"
#include "ECS/Component/Material/XJSurfaceMaterialComponent.h"
#include <unordered_set>
#include <limits>
#include "ECS/Component/XJTransformComponent.h"
#include "ECS/XJScene.h"
#include "Render/XJRenderTarget.h"
#include <algorithm>

namespace XJ
{
    XJMesh* XJMeshWireframeMaterialSystem::WireMesh(const std::shared_ptr<XJMesh>& source)
    {
        if (!source) return nullptr;
        if (auto it = mWireMeshes.find(source); it != mWireMeshes.end()) return it->second.get();
        const auto& positions = source->GetCpuPositions();
        const auto& triangles = source->GetCpuIndices();
        auto ranges = source->GetSubmeshes();
        std::vector<uint32_t> lines;
        for (auto& range : ranges)
        {
            const size_t first = range.FirstIndex, count = range.IndexCount;
            if (first > triangles.size() || count > triangles.size() - first || count % 3 != 0 ||
                count > (std::numeric_limits<uint32_t>::max() - lines.size()) / 2) return nullptr;
            range.FirstIndex = static_cast<uint32_t>(lines.size());
            std::unordered_set<uint64_t> seen;
            for (size_t i = first; i < first + count; i += 3)
                for (unsigned j = 0; j < 3; ++j)
                {
                    const auto a = triangles[i+j], b = triangles[i+(j+1)%3];
                    if (a >= positions.size() || b >= positions.size()) return nullptr;
                    const uint64_t key = (uint64_t(std::min(a,b)) << 32) | std::max(a,b);
                    if (a != b && seen.insert(key).second) { lines.push_back(a); lines.push_back(b); }
                }
            range.IndexCount = static_cast<uint32_t>(lines.size()) - range.FirstIndex;
        }
        if (lines.empty()) return nullptr;
        std::vector<XJVulkanVertex> vertices(positions.size());
        for (size_t i = 0; i < positions.size(); ++i) vertices[i].position = positions[i];
        return mWireMeshes.emplace(source, std::make_shared<XJMesh>(
            XJGetDevice(), vertices, lines, std::move(ranges))).first->second.get();
    }

    void XJMeshWireframeMaterialSystem::OnRender(XJVulkanCommandBuffer cmd, XJRenderTarget* target)
    {
        if (!target || target->GetViewOptions().Mode != XJRenderViewMode::Wireframe) return;
        auto* scene = XJGetScene();
        glm::mat4 vp;
        if (!scene || !BeginLines(cmd, target, vp)) return;
        const auto& registry = scene->XJGetEcsRegistry();
        std::erase_if(mWireMeshes, [](const auto& item) { return item.first.expired(); });
        const auto renderSlots = [&](const XJTransformComponent& transform, const auto& material)
        {
            glm::mat4 model;
            if (!transform.XJGetOwner()->IsActiveInHierarchy() || transform.ReadWorldMatrix(model) != XJTransformStatus::Success) return;
            for (const auto& slot : material.XJGetSlots())
                DrawLines(cmd, target, WireMesh(slot.Mesh), vp * model, glm::vec4(0.85f, 0.9f, 0.95f, 1.f), slot.SubmeshIndex);
        };
        registry.view<XJTransformComponent, XJSurfaceMaterialComponent>().each([&](const XJTransformComponent& t, const XJSurfaceMaterialComponent& m){ renderSlots(t,m); });
        registry.view<XJTransformComponent, XJBaseMaterialComponent>().each([&](const XJTransformComponent& t, const XJBaseMaterialComponent& m){ renderSlots(t,m); });
    }

    void XJMeshWireframeMaterialSystem::OnDestroy()
    {
        mWireMeshes.clear();
        XJEditorLineMaterialSystem::OnDestroy();
    }
}
