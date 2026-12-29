#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace XJ
{
    struct XJRenderLight;
}

namespace XJ::LightGizmoGeometry
{
    struct LineGeometry
    {
        std::vector<glm::vec3> Vertices;
        std::vector<uint32_t> Indices;
    };

    LineGeometry BuildPointGeometry();
    LineGeometry BuildDirectionalGeometry();
    LineGeometry BuildSpotGeometry();

    glm::mat4 BuildModel(const XJRenderLight& light);
}
