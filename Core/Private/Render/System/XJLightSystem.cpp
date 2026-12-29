#include "Render/System/XJLightSystem.h"

#include "ECS/Component/XJLightComponent.h"
#include "ECS/Component/XJTransformComponent.h"
#include "ECS/XJScene.h"
#include "Render/XJLightUbo.h"

#include <cmath>

namespace XJ
{
    bool XJLightSystem::TryExtract(const XJTransformComponent& transform,
        const XJLightComponent& light, XJRenderLight& out)
    {
        const auto* owner = light.XJGetOwner();
        if (!owner || !owner->IsActiveInHierarchy())
            return false;

        XJRenderLight item;
        if (transform.ReadWorldPosition(item.Position) != XJTransformStatus::Success)
            return false;

        item.Type = light.XJGetLightType();
        if (item.Type != XJLightType::Point)
        {
            // 局部 +X 是光照方向。只使用世界旋转，避免父节点的非均匀缩放改变方向。
            glm::dquat rotation;
            if (transform.ReadWorldRotation(rotation) != XJTransformStatus::Success)
                return false;
            item.Direction = glm::normalize(glm::vec3{rotation * glm::dvec3{1.0, 0.0, 0.0}});
        }

        item.Enabled = light.XJGetEnable();
        item.Color = light.XJGetColor();
        item.Intensity = light.XJGetIntensity();
        item.Range = light.XJGetRange();
        item.InnerAngleDegrees = light.XJGetInnerAngleDegrees();
        item.OuterAngleDegrees = light.XJGetOuterAngleDegrees();
        out = item;
        return true;
    }

    void XJLightSystem::Collect(const XJScene& scene, std::vector<XJRenderLight>& lights)
    {
        lights.clear();
        auto view = scene.XJGetEcsRegistry().view<XJLightComponent, XJTransformComponent>();
        view.each([&](const XJLightComponent& light, const XJTransformComponent& transform)
        {
            XJRenderLight item;
            if (TryExtract(transform, light, item))
                lights.push_back(item);
        });
    }

    void XJLightSystem::BuildLightUbo(std::span<const XJRenderLight> lights, XJLightUbo& out)
    {
        out = {};
        for (const auto& light : lights)
        {
            // 关闭的灯仍可在编辑器中显示和拾取，只有参与着色的灯占用 GPU 槽位。
            if (!light.Enabled)
                continue;

            const glm::vec4 color{light.Color, 1.0f};
            switch (light.Type)
            {
                case XJLightType::Directional:
                    // 沿用原来的遍历顺序，最后一个有效方向光写入唯一槽位。
                    out.Directional.DirectionIntensity = glm::vec4(light.Direction, light.Intensity);
                    out.Directional.ColorEnabled = color;
                    out.DirectionalCount = 1;
                    break;

                case XJLightType::Point:
                {
                    if (out.PointCount >= XJ_MAX_POINT_LIGHTS)
                        break;
                    auto& point = out.Points[out.PointCount++];
                    point.PositionIntensity = glm::vec4(light.Position, light.Intensity);
                    point.ColorEnabled = color;
                    point.RangeData = glm::vec4(light.Range, 0.0f, 0.0f, 0.0f);
                    break;
                }

                case XJLightType::Spot:
                {
                    if (out.SpotCount >= XJ_MAX_SPOT_LIGHTS)
                        break;
                    auto& spot = out.Spots[out.SpotCount++];
                    spot.PositionIntensity = glm::vec4(light.Position, light.Intensity);
                    spot.ColorEnabled = color;
                    // 编辑器和组件使用半角度数，Lit.frag 使用半角余弦。
                    const float innerCos = std::cos(glm::radians(light.InnerAngleDegrees));
                    const float outerCos = std::cos(glm::radians(light.OuterAngleDegrees));
                    spot.DirectionAngle = glm::vec4(light.Direction, innerCos);
                    spot.RangeOuter = glm::vec4(light.Range, outerCos, 0.0f, 0.0f);
                    break;
                }
            }
        }
    }
}
