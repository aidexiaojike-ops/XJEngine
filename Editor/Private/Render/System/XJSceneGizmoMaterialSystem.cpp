#include "Render/System/XJSceneGizmoMaterialSystem.h"

#include "ECS/Component/XJCameraComponent.h"
#include "ECS/Component/XJLightComponent.h"
#include "ECS/Component/XJTransformComponent.h"
#include "ECS/XJScene.h"
#include "Graphic/XJVulkanVertex.h"
#include "Render/Resource/XJMesh.h"
#include "Render/XJRenderTarget.h"
#include "Tools/XJCameraGizmoGeometry.h"
#include "Tools/XJLightGizmoGeometry.h"

#include <cstddef>
#include <vector>

namespace XJ
{
    namespace
    {
        template <typename Positions, typename Indices>
        std::shared_ptr<XJMesh> CreateGizmoMesh(const Positions& positions, const Indices& lineIndices)
        {
            std::vector<XJVulkanVertex> vertices;
            vertices.reserve(positions.size());
            for (const glm::vec3& position : positions)
            {
                XJVulkanVertex vertex{};
                vertex.position = position;
                vertices.push_back(vertex);
            }
            const std::vector<uint32_t> indices(lineIndices.begin(), lineIndices.end());
            return std::make_shared<XJMesh>(vertices, indices);
        }

        std::shared_ptr<XJMesh> CreateLightGizmoMesh(const LightGizmoGeometry::LineGeometry& geometry)
        {
            return CreateGizmoMesh(geometry.Vertices, geometry.Indices);
        }
    }

    void XJSceneGizmoMaterialSystem::OnInit(XJVulkanRenderPass* renderPass)
    {
        XJEditorLineMaterialSystem::OnInit(renderPass);
        if (!XJGetDevice() || !renderPass) return;
        mDirectionalMesh = CreateLightGizmoMesh(LightGizmoGeometry::BuildDirectionalGeometry());
        mPointMesh = CreateLightGizmoMesh(LightGizmoGeometry::BuildPointGeometry());
        mSpotMesh = CreateLightGizmoMesh(LightGizmoGeometry::BuildSpotGeometry());
        mCameraMesh = CreateGizmoMesh(CameraGizmoGeometry::Vertices, CameraGizmoGeometry::Indices);

    }

    void XJSceneGizmoMaterialSystem::OnRender(VkCommandBuffer cmdBuffer, XJRenderTarget* renderTarget)
    {
        XJScene* scene = XJGetScene();
        if (!scene || !renderTarget) return;
        const auto& registry = scene->XJGetEcsRegistry();
        auto lights = registry.view<XJTransformComponent, XJLightComponent>();
        auto cameras = registry.view<XJCameraComponent>();
        if (lights.begin() == lights.end() && cameras.begin() == cameras.end()) return;
        glm::mat4 vp;
        if (!BeginLines(cmdBuffer, renderTarget, vp)) return;

        lights.each([&](auto, const XJTransformComponent& transform, const XJLightComponent& light)
        {
            if (!transform.XJGetOwner()->IsActiveInHierarchy()) return;
            XJMesh* mesh = nullptr;

            switch (light.XJGetLightType())
            {
                case XJLightType::Directional:
                    mesh = mDirectionalMesh.get();
                    break;
                case XJLightType::Point:
                    mesh = mPointMesh.get();
                    break;
                case XJLightType::Spot:
                    mesh = mSpotMesh.get();
                    break;
            }

            glm::mat4 model;
            if (!LightGizmoGeometry::TryBuildModel(transform, light, model))
                return;

            const glm::vec4 color = light.XJGetEnable()
                ? glm::vec4(glm::clamp(light.XJGetColor(), glm::vec3(0.0f), glm::vec3(1.0f)), 1.0f)
                : glm::vec4(0.35f, 0.35f, 0.35f, 1.0f);

            DrawLines(cmdBuffer, renderTarget, mesh, vp * model, color);
        });

        cameras.each([&](const XJCameraComponent& camera)
        {
            const auto* entity = camera.XJGetOwner();
            if (!entity || !entity->IsActiveInHierarchy() || entity->XJGetUUID() == renderTarget->XJGetCameraId())
                return;

            glm::mat4 model;
            if (!CameraGizmoGeometry::TryBuildModel(camera, model))
                return;
            const glm::vec4 color = camera.XJGetEnabled()
                ? glm::vec4(0.35f, 0.75f, 1.0f, 1.0f)
                : glm::vec4(0.35f, 0.35f, 0.35f, 1.0f);
            DrawLines(cmdBuffer, renderTarget, mCameraMesh.get(), vp * model, color);
        });
    }

    void XJSceneGizmoMaterialSystem::OnDestroy()
    {
        XJEditorLineMaterialSystem::OnDestroy();
        mCameraMesh.reset();
        mSpotMesh.reset();
        mPointMesh.reset();
        mDirectionalMesh.reset();
    }
}
