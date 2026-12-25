#ifndef XJ_MESH_ASSET_LOADER_H
#define XJ_MESH_ASSET_LOADER_H

#include "Asset/XJAsset.h"

#include <memory>
#include <unordered_map>

namespace XJ
{
    class XJMesh;
    class XJRenderResourceManager;

    struct XJMeshAssetLoadContext//加载网格资产时的上下文信息
    {
        XJRenderResourceManager* Resources = nullptr;
    };

    class XJMeshAssetLoader
    {
        public:
            static std::shared_ptr<XJMesh> LoadMesh(XJAssetHandle handle, XJMeshAssetLoadContext& context);
    };
}
#endif