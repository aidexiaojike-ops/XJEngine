#ifndef XJ_MODEL_ASSET_H
#define XJ_MODEL_ASSET_H

#include "Asset/XJMeshAsset.h"
#include <glm/gtc/quaternion.hpp>
#include <memory>
#include <string>
#include <vector>

namespace XJ
{
    struct XJModelNode
    {
        std::string Name;
        int Parent = -1; // Nodes 下标；父节点排在子节点前面
        int Mesh = -1;   // Meshes 下标；-1 表示只有 Transform
        int SourceNodeIndex = -1; // 导入诊断使用，不作为持久身份

        glm::dvec3 Translation{0.0};
        glm::dquat Rotation{1.0, 0.0, 0.0, 0.0};
        glm::dvec3 Scale{1.0};

        glm::dmat4 LocalMatrix() const
        {
            glm::dmat4 matrix = glm::mat4_cast(Rotation);
            for (int axis = 0; axis < 3; ++axis)
                matrix[axis] *= Scale[axis];
            matrix[3] = glm::dvec4(Translation, 1.0);
            return matrix;
        }
    };

    class XJModelAsset final : public XJAsset
    {
        public:
            std::vector<XJModelNode> Nodes;
            std::vector<std::shared_ptr<const XJMeshAsset>> Meshes;
            XJBoundingBox Bounds; // 所有 mesh 实例的模型空间 AABB
    };
}

#endif