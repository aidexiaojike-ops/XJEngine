#include "Asset/Loader/XJMeshAssetLoader.h"
#include "Render/Resource/XJRenderResourceManager.h"

#include <spdlog/spdlog.h>

namespace XJ
{
    std::shared_ptr<XJMesh> XJMeshAssetLoader::LoadMesh(XJAssetHandle handle, XJMeshAssetLoadContext& context)
    {
        if (!context.Resources)
        {
            spdlog::error(
                "Mesh loader missing "
                "RenderResourceManager.");

            return nullptr;
        }

        return context.Resources->AcquireMesh(handle);
    }
}