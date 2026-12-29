#include "Render/XJRenderWorld.h"

#include "ECS/XJEntity.h"
#include "ECS/XJScene.h"
#include "ECS/Component/Material/XJBaseMaterialComponent.h"
#include "ECS/Component/Material/XJSurfaceMaterialComponent.h"
#include "ECS/Component/XJCameraComponent.h"
#include "ECS/Component/XJTransformComponent.h"

#include <type_traits>

namespace XJ
{
    namespace
    {
        template<typename MaterialComponent>
        void CollectItems(const XJScene& scene, bool wireframe, std::vector<XJMaterialRenderItem>& items)
        {
            auto view = scene.XJGetEcsRegistry().view<XJTransformComponent, MaterialComponent>();
            view.each([&](const XJTransformComponent& transform, const MaterialComponent& component)
            {
                const auto* owner = transform.XJGetOwner();
                if (!owner || !owner->IsActiveInHierarchy())
                    return;

                glm::mat4 model;
                if (transform.ReadWorldMatrix(model) != XJTransformStatus::Success)
                    return;

                for (const auto& slot : component.XJGetSlots())
                {
                    // 线框只需要几何数据，基础材质也不依赖表面材质的描述符索引。
                    if (!slot.Mesh || (!wireframe && !slot.Material))
                        continue;
                    if constexpr (std::is_same_v<MaterialComponent, XJSurfaceMaterialComponent>)
                    {
                        if (!wireframe && slot.Material->XJGetIndex() < 0)
                            continue;
                    }

                    items.push_back({slot.Material, slot.Mesh, slot.SubmeshIndex, model});
                }
            });
        }
    }

    void XJRenderWorld::Clear()
    {
        // 保留列表容量，下一次录制复用。
        mSurfaceItems.clear();
        mBaseItems.clear();
        mLights.clear();
        mLightData = {};
        mViewMatrix = glm::mat4{1.0f};
        mProjectionMatrix = glm::mat4{1.0f};
        mCameraPosition = glm::vec3{0.0f};
        mHasValidCamera = false;
    }

    void XJRenderWorld::Build(const XJScene* scene, XJEntity* camera, XJRenderViewMode mode)
    {
        Clear();

        // Play 时 Scene 视口可以用编辑器相机观察运行时场景。
        if (XJEntity::HasComponent<XJCameraComponent>(camera))
        {
            auto& component = camera->GetComponent<XJCameraComponent>();
            if (component.XJGetEnabled() && component.TryGetViewMatrix(mViewMatrix))
            {
                mHasValidCamera = true;
                mProjectionMatrix = component.XJGetProjectionMatrix();
                mCameraPosition = component.XJGetPosition();
            }
        }

        if (!scene)
            return;

        const bool wireframe = mode == XJRenderViewMode::Wireframe;
        CollectItems<XJSurfaceMaterialComponent>(*scene, wireframe, mSurfaceItems);
        CollectItems<XJBaseMaterialComponent>(*scene, wireframe, mBaseItems);

        // 线框和空场景仍可能需要显示灯光图标。
        XJLightSystem::Collect(*scene, mLights);
        if (!wireframe && !mSurfaceItems.empty())
            XJLightSystem::BuildLightUbo(mLights, mLightData);
    }
}
