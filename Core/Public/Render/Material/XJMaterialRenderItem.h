#ifndef XJ_MATERIAL_RENDER_ITEM_H
#define XJ_MATERIAL_RENDER_ITEM_H

#include <glm/mat4x4.hpp>
#include <cstdint>
#include <memory>

namespace XJ
{
    class XJMaterial;
    class XJMesh;

    struct XJMaterialRenderItem
    {
        // 录制期间持有资源，避免场景组件替换后留下悬空指针。线框允许材质为空。
        std::shared_ptr<XJMaterial> Material;
        std::shared_ptr<XJMesh> Mesh;
        // 指向 Mesh 内部真正需要绘制的 submesh。
        uint32_t SubmeshIndex = 0;
        
        glm::mat4 ModelMatrix{1.0f};
    };
}

#endif
