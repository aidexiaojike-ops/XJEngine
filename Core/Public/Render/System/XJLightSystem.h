#ifndef XJ_LIGHT_SYSTEM_H
#define XJ_LIGHT_SYSTEM_H

#include <glm/vec3.hpp>
#include <span>
#include <vector>

namespace XJ
{
    class XJScene;
    class XJTransformComponent;
    class XJLightComponent;
    enum class XJLightType;
    struct XJLightUbo;

    // 只保存当前视口需要的世界空间数据，不持有 ECS 组件。
    struct XJRenderLight
    {
        XJLightType Type{};
        bool Enabled = false;
        glm::vec3 Position{0.0f};
        glm::vec3 Direction{1.0f, 0.0f, 0.0f};
        glm::vec3 Color{1.0f};
        float Intensity = 0.0f;
        float Range = 0.0f;
        float InnerAngleDegrees = 0.0f;
        float OuterAngleDegrees = 0.0f;
    };

    class XJLightSystem
    {
        public:
            static bool TryExtract(const XJTransformComponent& transform,
                const XJLightComponent& light, XJRenderLight& out);
            static void Collect(const XJScene& scene, std::vector<XJRenderLight>& lights);
            static void BuildLightUbo(std::span<const XJRenderLight> lights, XJLightUbo& out);
    };
}

#endif
