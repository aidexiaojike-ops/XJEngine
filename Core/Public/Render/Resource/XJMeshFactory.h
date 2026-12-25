#ifndef XJ_MESH_FACTORY_H
#define XJ_MESH_FACTORY_H

#include "Asset/XJMeshAsset.h"
#include "Render/Resource/XJMesh.h"

#include <memory>

namespace XJ
{
    class XJVulkanDevice;


    // 负责将 CPU MeshAsset 转换成 GPU Mesh。
    // 工厂不保存资源缓存。
    class XJMeshFactory
    {
        public:

            static std::shared_ptr<XJMesh>
                CreateFromAsset(
                    XJVulkanDevice* device,
                    const XJMeshAsset& asset);


            static std::shared_ptr<XJMesh>
                CreateCubeMesh(
                    XJVulkanDevice* device);
    };
}

#endif